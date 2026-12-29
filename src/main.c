/* Skyrim Launch Fix - a payload for jailbroken PS5 consoles
 *
 * Skyrim (PS5) opens its files by exact name, such as "Skyrim - Shaders.bsa". A packaged
 * game ignores upper and lower case, but the console's own drive doesn't. When the game
 * runs from a folder that has "skyrim - shaders.bsa" instead, it can't find its shaders
 * and closes about a second after launch.
 *
 * This finds the Skyrim folder and gives each file the spelling the game asks for. No file
 * contents are changed.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#ifndef VERSION
#define VERSION "1.0.0"
#endif
#ifndef LOG_PATH
#define LOG_PATH "/data/skyrim-launch-fix.log"
#endif
#ifndef LINKS_DIR
#define LINKS_DIR "/user/app"
#endif

#define NAME_SIZE 256
#define PATH_SIZE 1024
#define MAX_COPIES 16

/* ---- PS5 notification ------------------------------------------------------------- */

typedef struct notify_request {
  char unused[45];
  char message[3075];
} notify_request_t;

int sceKernelSendNotificationRequest(int, notify_request_t *, size_t, int);

static void
notify(const char *message) {
  notify_request_t req;

  memset(&req, 0, sizeof req);
  snprintf(req.message, sizeof req.message, "%s", message);
  sceKernelSendNotificationRequest(0, &req, sizeof req, 0);
}

/* ---- log: a file on the console, and whoever sent the payload ---------------------- */

static FILE *log_file;

static void
say(const char *format, ...) {
  va_list args;

  va_start(args, format);
  vprintf(format, args);
  va_end(args);
  fflush(stdout);

  if (log_file) {
    va_start(args, format);
    vfprintf(log_file, format, args);
    va_end(args);
    fflush(log_file);
  }
}

/* ---- names and paths --------------------------------------------------------------- */

typedef struct result {
  int fixed;     /* renamed or added */
  int failed;    /* wrong, and couldn't be changed */
  int read_only; /* failed because the copy is on a read-only mount */
} result_t;

typedef enum { NOT_THERE, OTHER_CASE, EXACT } match_t;

/* Look a name up by reading the folder, so the answer is its real spelling on disk. */
static match_t
find_name(const char *dir, const char *want, char found[NAME_SIZE]) {
  match_t match = NOT_THERE;
  struct dirent *entry;
  DIR *d = opendir(dir);

  if (!d) {
    return NOT_THERE;
  }
  while (match != EXACT && (entry = readdir(d))) {
    if (!strcmp(entry->d_name, want)) {
      match = EXACT;
    } else if (strcasecmp(entry->d_name, want)) {
      continue;
    } else {
      match = OTHER_CASE;
    }
    snprintf(found, NAME_SIZE, "%s", entry->d_name);
  }
  closedir(d);
  return match;
}

/* Returns 0, or -1 if the result doesn't fit. */
static int
join(char out[PATH_SIZE], const char *dir, const char *name) {
  int n = snprintf(out, PATH_SIZE, "%s/%s", dir, name);

  return n < 0 || n >= PATH_SIZE ? -1 : 0;
}

/* Full path of something in dir, however it's spelled on disk. Returns 0 if it's there. */
static int
locate(char out[PATH_SIZE], const char *dir, const char *want) {
  char found[NAME_SIZE];

  return find_name(dir, want, found) == NOT_THERE ? -1 : join(out, dir, found);
}

static void
failed(result_t *r, const char *what, const char *path) {
  int error = errno;

  r->failed++;
  r->read_only |= error == EROFS;
  say("  FAILED %s %s: %s\n", what, path, strerror(error));
}

/* Give one file or folder the exact spelling the game asks for. */
static void
fix_name(result_t *r, const char *dir, const char *want) {
  char found[NAME_SIZE], from[PATH_SIZE], to[PATH_SIZE];
  struct stat st;

  if (find_name(dir, want, found) != OTHER_CASE || join(from, dir, found) || join(to, dir, want)) {
    return;
  }
  if (!stat(to, &st)) {
    return; /* this drive ignores case (exFAT), so the game finds the file as it is */
  }
  if (rename(from, to)) {
    failed(r, "rename", from);
    return;
  }
  r->fixed++;
  say("  %s -> %s\n", found, want);
}

/* ---- the names the game uses ------------------------------------------------------- */

static char *
trim(char *s) {
  char *end;

  while (isspace((unsigned char)*s)) {
    s++;
  }
  end = s + strlen(s);
  while (end > s && isspace((unsigned char)end[-1])) {
    *--end = 0;
  }
  return s;
}

/* Only plain file names: whatever a text file says, nothing outside the folder is touched. */
static int
is_plain_name(const char *s) {
  return *s && *s != '.' && !strpbrk(s, "/\\") && strlen(s) < NAME_SIZE;
}

/* Skyrim.INI and each Skyrim_<language>.INI list the archives to load. */
static void
fix_listed_archives(result_t *r, const char *ini, const char *data) {
  static const char key[] = "sResourceArchiveList";
  char line[4096], *name, *rest;
  FILE *f = fopen(ini, "r");

  if (!f) {
    failed(r, "open", ini);
    return;
  }
  while (fgets(line, sizeof line, f)) {
    if (strncasecmp(line, key, sizeof key - 1) || !(rest = strchr(line, '='))) {
      continue;
    }
    rest++;
    while ((name = strsep(&rest, ","))) {
      name = trim(name);
      if (is_plain_name(name)) {
        fix_name(r, data, name);
      }
    }
  }
  fclose(f);
}

/* Skyrim.ccc lists the Creation Club plugins. Each has an archive of the same name. */
static void
fix_listed_plugins(result_t *r, const char *ccc, const char *data) {
  char line[NAME_SIZE], archive[NAME_SIZE + 4], *name, *dot;
  FILE *f = fopen(ccc, "r");

  if (!f) {
    failed(r, "open", ccc);
    return;
  }
  while (fgets(line, sizeof line, f)) {
    name = trim(line);
    if (!is_plain_name(name) || !(dot = strrchr(name, '.'))) {
      continue;
    }
    fix_name(r, data, name);
    snprintf(archive, sizeof archive, "%.*s.bsa", (int)(dot - name), name);
    fix_name(r, data, archive);
  }
  fclose(f);
}

/* The game asks for Skyrim.INI, then Skyrim_<language>.INI. These are the codes built into it. */
static void
fix_settings(result_t *r, const char *root, const char *data) {
  static const char *const suffixes[] = {
    "",      "_und", "_mul",  "_en", "_fr", "_it",     "_de",     "_es", "_esmx", "_pl", "_ja",
    "_nl",   "_pt",  "_ptbr", "_ru", "_ko", "_zhhant", "_zhhans", "_fi", "_sv",   "_da", "_no",
  };
  char name[NAME_SIZE], path[PATH_SIZE];

  for (size_t i = 0; i < sizeof suffixes / sizeof *suffixes; i++) {
    snprintf(name, sizeof name, "Skyrim%s.INI", suffixes[i]);
    fix_name(r, root, name);
    if (!locate(path, root, name)) {
      fix_listed_archives(r, path, data);
    }
  }
}

/* ---- intro video ------------------------------------------------------------------- */

static int
copy_file(const char *from, const char *to, off_t size) {
  enum { CHUNK = 1 << 20 };
  char *buffer = malloc(CHUNK);
  int in = open(from, O_RDONLY), out = open(to, O_WRONLY | O_CREAT | O_TRUNC, 0666);
  int error = 0;
  off_t copied = 0;
  ssize_t n = 0;

  if (!buffer || in < 0 || out < 0) {
    error = errno ? errno : ENOMEM;
  }
  while (!error && (n = read(in, buffer, CHUNK)) > 0) {
    for (ssize_t done = 0, w; done < n; done += w) {
      if ((w = write(out, buffer + done, (size_t)(n - done))) <= 0) {
        error = errno ? errno : EIO;
        break;
      }
      copied += w;
    }
  }
  if (!error && (n < 0 || copied != size)) {
    error = n < 0 ? errno : EIO;
  }
  if (in >= 0) {
    close(in);
  }
  if (out >= 0 && close(out) && !error) {
    error = errno;
  }
  free(buffer);
  if (error) {
    unlink(to);
    errno = error;
    return -1;
  }
  return 0;
}

/* The intro is opened as Data/Video/BGS_Logo.bik while everything else needs data/, so on a
 * drive that tells the two apart it has to be in both. */
static void
add_intro_video(result_t *r, const char *root, const char *data) {
  static const char intro[] = "BGS_Logo.bik";
  char dir[PATH_SIZE], from[PATH_SIZE], to[PATH_SIZE], part[PATH_SIZE];
  struct stat source, st;

  if (locate(dir, data, "video") || locate(from, dir, intro) || stat(from, &source)) {
    say("  no intro video in this copy\n");
    return;
  }
  if (join(dir, root, "Data/Video") || join(to, dir, intro) || join(part, dir, "BGS_Logo.part")) {
    return;
  }
  if (!stat(to, &st) && st.st_size == source.st_size) {
    return;
  }
  join(dir, root, "Data");
  if (mkdir(dir, 0777) && errno != EEXIST) {
    failed(r, "create", dir);
    return;
  }
  join(dir, root, "Data/Video");
  if (mkdir(dir, 0777) && errno != EEXIST) {
    failed(r, "create", dir);
    return;
  }
  if (copy_file(from, part, source.st_size) || rename(part, to)) {
    failed(r, "copy", to);
    return;
  }
  r->fixed++;
  say("  added Data/Video/%s\n", intro);
}

/* ---- finding Skyrim ---------------------------------------------------------------- */

static int
is_skyrim(const char *root) {
  char data[PATH_SIZE], path[PATH_SIZE];
  struct stat st;

  /* param.json is PS5 only. The PS4 version is a different build and isn't touched. */
  return !join(path, root, "sce_sys/param.json") && !stat(path, &st) &&
         !locate(path, root, "Skyrim.ccc") && !locate(data, root, "data") &&
         !locate(path, data, "Skyrim - Shaders.bsa");
}

typedef struct copies {
  int count;
  struct {
    dev_t dev;
    ino_t ino;
  } seen[MAX_COPIES];
  result_t total;
} copies_t;

static void
fix_copy(copies_t *copies, const char *root) {
  static const char *const files[] = {
    "Skyrim.esm",     "Update.esm",     "Dawnguard.esm",
    "HearthFires.esm", "Dragonborn.esm", "MarketplaceTextures.bsa",
  };
  char data[PATH_SIZE], path[PATH_SIZE];
  result_t r = {0};
  struct stat st;

  if (stat(root, &st) || !S_ISDIR(st.st_mode) || !is_skyrim(root)) {
    return;
  }
  for (int i = 0; i < copies->count; i++) {
    if (copies->seen[i].dev == st.st_dev && copies->seen[i].ino == st.st_ino) {
      return; /* the same folder, reached another way */
    }
  }
  if (copies->count == MAX_COPIES) {
    return;
  }
  copies->seen[copies->count].dev = st.st_dev;
  copies->seen[copies->count].ino = st.st_ino;
  copies->count++;
  say("%s\n", root);

  fix_name(&r, root, "data");
  fix_name(&r, root, "Skyrim.ccc");
  if (!join(data, root, "data")) {
    fix_settings(&r, root, data);
    for (size_t i = 0; i < sizeof files / sizeof *files; i++) {
      fix_name(&r, data, files[i]);
    }
    if (!locate(path, root, "Skyrim.ccc")) {
      fix_listed_plugins(&r, path, data);
    }
    fix_name(&r, data, "images");
    add_intro_video(&r, root, data);
  }
  say("  %d changed, %d failed\n", r.fixed, r.failed);

  copies->total.fixed += r.fixed;
  copies->total.failed += r.failed;
  copies->total.read_only |= r.read_only;
}

/* Every folder in dir, and every folder in those. */
static void
scan(copies_t *copies, const char *dir, int depth) {
  char path[PATH_SIZE];
  struct dirent *entry;
  struct stat st;
  DIR *d = opendir(dir);

  if (!d) {
    return;
  }
  while ((entry = readdir(d))) {
    if (entry->d_name[0] == '.' || join(path, dir, entry->d_name) || stat(path, &st) ||
        !S_ISDIR(st.st_mode)) {
      continue;
    }
    if (is_skyrim(path)) {
      fix_copy(copies, path);
    } else if (depth > 1) {
      scan(copies, path, depth - 1);
    }
  }
  closedir(d);
}

/* ShadowMountPlus notes where each game really is, which covers custom folders. */
static void
follow_links(copies_t *copies) {
  char path[PATH_SIZE], link[PATH_SIZE];
  struct dirent *entry;
  DIR *d = opendir(LINKS_DIR);
  FILE *f;

  if (!d) {
    return;
  }
  while ((entry = readdir(d))) {
    if (snprintf(path, sizeof path, LINKS_DIR "/%s/mount.lnk", entry->d_name) < (int)sizeof path &&
        (f = fopen(path, "r"))) {
      if (fgets(link, sizeof link, f)) {
        fix_copy(copies, trim(link));
      }
      fclose(f);
    }
  }
  closedir(d);
}

static void
find_copies(copies_t *copies) {
#ifdef TEST_ROOT
  scan(copies, TEST_ROOT, 2);
#else
  static const char *const folders[] = {"homebrew", "etaHEN/games"};
  static const char *const drives[] = {"/data",     "/mnt/ext0", "/mnt/ext1", "/mnt/usb0",
                                       "/mnt/usb1", "/mnt/usb2", "/mnt/usb3", "/mnt/usb4",
                                       "/mnt/usb5", "/mnt/usb6", "/mnt/usb7"};
  char path[PATH_SIZE];

  for (size_t i = 0; i < sizeof drives / sizeof *drives; i++) {
    for (size_t j = 0; j < sizeof folders / sizeof *folders; j++) {
      if (!join(path, drives[i], folders[j])) {
        scan(copies, path, 2);
      }
    }
  }
#endif
  follow_links(copies);
}

int
main(void) {
  copies_t copies = {0};
  const result_t *total = &copies.total;
  char message[256];
  time_t now = time(NULL);

  signal(SIGPIPE, SIG_IGN); /* finish the job even if the sender hangs up */
  umask(0);
  log_file = fopen(LOG_PATH, "a");
  say("Skyrim Launch Fix " VERSION ", %s", ctime(&now));
  find_copies(&copies);

  if (!copies.count) {
    snprintf(message, sizeof message, "Skyrim wasn't found. Put its folder in /data/homebrew, then run this again.");
  } else if (total->read_only) {
    snprintf(message, sizeof message, "This Skyrim copy is read-only, so its file names can't be changed. Use a folder instead of an image.");
  } else if (total->failed) {
    snprintf(message, sizeof message, "%d Skyrim file name%s couldn't be changed. Details are in " LOG_PATH, total->failed, total->failed == 1 ? "" : "s");
  } else if (total->fixed) {
    snprintf(message, sizeof message, "Skyrim is fixed: %d file name%s changed. You can start the game now.", total->fixed, total->fixed == 1 ? "" : "s");
  } else {
    snprintf(message, sizeof message, "Skyrim's file names are already right. Nothing was changed.");
  }
  say("%s\n\n", message);
  notify(message);
  if (log_file) {
    fclose(log_file);
  }
  return !copies.count || total->failed;
}
