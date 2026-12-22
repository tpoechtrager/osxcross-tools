// A program that links /usr/lib/libsqlite3.dylib (OPTLIBS=sqlite3): a database in a file with transactions, a second
// connection that finds it locked, full text search and a function written in C. The exit code is the number of the
// first failed check.
#include <sqlite3.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static int n;
#define CHECK(c)   \
  do {             \
    n++;           \
    if (!(c))      \
      return n;    \
  } while (0)

static void twice(sqlite3_context* c, int argc, sqlite3_value** argv) {
  (void)argc;
  sqlite3_result_int64(c, 2 * sqlite3_value_int64(argv[0]));
}

static char result[256];

static int collect(void* d, int cols, char** v, char** names) {
  (void)d;
  (void)names;
  for (int i = 0; i < cols; i++) {
    strcat(result, v[i] ? v[i] : "NULL");
    strcat(result, ";");
  }
  return 0;
}

static int sql(sqlite3* db, const char* s) {
  result[0] = 0;
  return sqlite3_exec(db, s, collect, 0, 0);
}

int main(void) {
  sqlite3 *db, *other;

  unlink("optlib.db");
  CHECK(sqlite3_open("optlib.db", &db) == SQLITE_OK);
  CHECK(sql(db, "create table t(i integer primary key, s text, r real)") == SQLITE_OK);
  CHECK(sql(db, "begin; insert into t(s, r) values('one', 1.5), ('two', 1e100), ('three', -0.25); commit") == SQLITE_OK);
  CHECK(sqlite3_create_function(db, "twice", 1, SQLITE_UTF8, 0, twice, 0, 0) == SQLITE_OK);
  CHECK(sql(db, "select s, r, twice(i) from t order by r") == SQLITE_OK);
  CHECK(!strcmp(result, "three;-0.25;6;one;1.5;2;two;1.0e+100;4;"));
  CHECK(sqlite3_open("optlib.db", &other) == SQLITE_OK);
  CHECK(sql(db, "begin exclusive") == SQLITE_OK);
  CHECK(sql(other, "select count(*) from t") == SQLITE_BUSY);
  CHECK(sql(db, "delete from t where i = 1; commit") == SQLITE_OK);
  CHECK(sql(other, "select count(*) from t") == SQLITE_OK && !strcmp(result, "2;"));
  CHECK(sql(db, "pragma journal_mode = wal") == SQLITE_OK && !strcmp(result, "wal;"));
  CHECK(sql(db, "create virtual table f using fts5(body); insert into f values('hello full text world')") == SQLITE_OK);
  CHECK(sql(other, "select rowid from f where f match 'full'") == SQLITE_OK && !strcmp(result, "1;"));
  CHECK(sql(db, "pragma integrity_check") == SQLITE_OK && !strcmp(result, "ok;"));
  sqlite3_close(other);
  CHECK(sqlite3_close(db) == SQLITE_OK);
  unlink("optlib.db");
  return 0;
}
