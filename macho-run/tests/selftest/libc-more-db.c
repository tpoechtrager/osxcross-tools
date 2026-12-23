// dbopen (btree, hash, recno) and the dbm_* calls of <ndbm.h>, with the structures of the SDK headers. The files are
// in $TMPDIR or /tmp. The exit code is the number of the first check that fails.
#include <db.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <ndbm.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int n;
#define CHECK(c) do { n++; if (!(c)) { fprintf(stderr, "check %d failed (errno %d)\n", n, errno); return n; } } while (0)

enum { KEYS = 2000 };

static DBT number(char* buf, int i) {
  DBT t;

  t.size = (size_t)sprintf(buf, "key%05d", i);
  t.data = buf;
  return t;
}

static int check_db(const char* path, DBTYPE type) {
  char name[64], big[10000];
  DBT key, data, got;
  DB* db = dbopen(path, O_RDWR | O_CREAT | O_TRUNC, 0600, type, 0);
  int i, seen = 0;

  CHECK(db != 0 && db->type == type);
  for (i = 0; i < KEYS; i++) {
    key = number(name, i);
    data = key;
    if (db->put(db, &key, &data, 0))
      break;
  }
  CHECK(i == KEYS);
  key = number(name, 5);
  CHECK(db->put(db, &key, &key, R_NOOVERWRITE) == 1);
  memset(big, 'b', sizeof big);
  data.data = big;
  data.size = sizeof big;
  CHECK(db->put(db, &key, &data, 0) == 0);
  CHECK(db->sync(db, 0) == 0);
  CHECK(db->close(db) == 0);
  db = dbopen(path, O_RDONLY, 0, type, 0);
  CHECK(db != 0);
  key = number(name, 1234);
  CHECK(db->get(db, &key, &got, 0) == 0 && got.size == key.size && !memcmp(got.data, name, got.size));
  key = number(name, 5);
  CHECK(db->get(db, &key, &got, 0) == 0 && got.size == sizeof big && !memcmp(got.data, big, got.size));
  key = number(name, KEYS);
  CHECK(db->get(db, &key, &got, 0) == 1);
  for (i = db->seq(db, &key, &data, R_FIRST); i == 0; i = db->seq(db, &key, &data, R_NEXT))
    seen++;
  CHECK(i == 1 && seen == KEYS);
  CHECK(db->put(db, &key, &key, 0) == -1);
  CHECK(db->close(db) == 0);
  return 0;
}

static int check_recno(const char* path) {
  DB* db = dbopen(path, O_RDWR | O_CREAT | O_TRUNC, 0600, DB_RECNO, 0);
  recno_t record;
  DBT key, data, got;
  char buf[16];
  FILE* f;

  CHECK(db != 0);
  for (record = 1; record <= 3; record++) {
    key.data = &record; // put points the key at its own copy of the number
    key.size = sizeof record;
    data = number(buf, (int)record);
    CHECK(db->put(db, &key, &data, 0) == 0);
  }
  record = 2;
  key.data = &record;
  key.size = sizeof record;
  CHECK(db->get(db, &key, &got, 0) == 0 && got.size == 8 && !memcmp(got.data, "key00002", 8));
  CHECK(db->del(db, &key, 0) == 0);
  CHECK(db->close(db) == 0);
  f = fopen(path, "r");
  CHECK(f && fgets(buf, sizeof buf, f) && !strcmp(buf, "key00001\n") && fgets(buf, sizeof buf, f) &&
        !strcmp(buf, "key00003\n"));
  fclose(f);
  return 0;
}

static int check_dbm(const char* path) {
  DBM* db = dbm_open(path, O_RDWR | O_CREAT | O_TRUNC, 0600);
  datum key, data, got;
  char name[64], file[PATH_MAX];
  int i, seen = 0;

  CHECK(db != 0);
  for (i = 0; i < 500; i++) {
    DBT t = number(name, i);

    key.dptr = t.data;
    key.dsize = t.size;
    if (dbm_store(db, key, key, DBM_INSERT))
      break;
  }
  CHECK(i == 500);
  CHECK(dbm_store(db, key, key, DBM_INSERT) == 1);
  data.dptr = "other";
  data.dsize = 5;
  CHECK(dbm_store(db, key, data, DBM_REPLACE) == 0);
  got = dbm_fetch(db, key);
  CHECK(got.dptr && got.dsize == 5 && !memcmp(got.dptr, "other", 5));
  for (got = dbm_firstkey(db); got.dptr; got = dbm_nextkey(db))
    seen++;
  CHECK(seen == 500);
  CHECK(dbm_delete(db, key) == 0);
  CHECK(dbm_fetch(db, key).dptr == 0);
  CHECK(dbm_error(db) == 0 && dbm_clearerr(db) == 0 && dbm_dirfno(db) >= 0);
  dbm_close(db);
  snprintf(file, sizeof file, "%s.db", path);
  CHECK(access(file, F_OK) == 0);
  unlink(file);
  return 0;
}

int main(void) {
  char dir[PATH_MAX], path[PATH_MAX];
  const char* tmp = getenv("TMPDIR");
  int r;

  snprintf(dir, sizeof dir, "%s/libc-more-db.XXXXXX", tmp && *tmp ? tmp : "/tmp");
  CHECK(mkdtemp(dir) != 0);
  snprintf(path, sizeof path, "%s/file", dir);
  r = check_db(path, DB_BTREE);
  if (!r)
    r = check_db(path, DB_HASH);
  if (!r)
    r = check_recno(path);
  unlink(path);
  if (!r)
    r = check_dbm(path);
  errno = 0;
  if (!r)
    CHECK(dbopen("/nonexistent/x", O_RDONLY, 0, DB_HASH, 0) == 0 && errno == ENOENT);
  errno = 0;
  if (!r)
    CHECK(dbopen(path, O_RDONLY, 0, (DBTYPE)9, 0) == 0 && errno == EINVAL);
  rmdir(dir);
  return r;
}
