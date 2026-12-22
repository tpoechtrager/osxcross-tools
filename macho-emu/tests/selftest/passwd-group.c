// The user and group databases (libc/user/passwd.c) against /etc/passwd and /etc/group of the host: selftest.sh passes the
// entry of the user and of the group that it finds there (PWNAME, PWDIR, PWSHELL, GRNAME; "-" if there is none). The
// cases without an entry and with a small buffer give what macOS 26 gives.
#include <errno.h>
#include <grp.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int fails;

static void check(const char* what, int ok) {
  printf("%s %s\n", ok ? "ok  " : "FAIL", what);
  fails += !ok;
}

int main(void) {
  const char *name = getenv("PWNAME"), *dir = getenv("PWDIR"), *shell = getenv("PWSHELL"), *gname = getenv("GRNAME");
  struct passwd pw, *r = (void*)1;
  struct group gr, *g = (void*)1;
  char buf[4096], small[4];

  if (!name || !dir || !shell || !gname) {
    printf("PWNAME, PWDIR, PWSHELL and GRNAME are needed\n");
    return 2;
  }
  if (strcmp(name, "-")) {
    struct passwd* p = getpwuid(getuid());

    check("getpwuid of the user", p && !strcmp(p->pw_name, name) && !strcmp(p->pw_dir, dir) &&
                                      !strcmp(p->pw_shell, shell) && p->pw_gid == getgid() && !strcmp(p->pw_class, ""));
    p = getpwnam(name);
    check("getpwnam of the user", p && p->pw_uid == getuid());
    // "********" for an account with a password (macOS 26: the user and root), "*" for one without
    check("pw_passwd of the user", p && !strcmp(p->pw_passwd, strstr(shell, "nologin") || strstr(shell, "false") ? "*" : "********"));
    check("getpwnam_r of the user", !getpwnam_r(name, &pw, buf, sizeof buf, &r) && r == &pw && pw.pw_uid == getuid());
    check("getpwuid_r with a small buffer: ERANGE", getpwuid_r(getuid(), &pw, small, sizeof small, &r) == ERANGE && !r);
    int n = 0, seen = 0;
    struct passwd* e;

    setpwent();
    while ((e = getpwent()))
      n++, seen |= !strcmp(e->pw_name, name);
    setpwent();
    e = getpwent();
    endpwent();
    check("getpwent lists the user and starts again", n > 0 && seen && e);
  }
  if (strcmp(gname, "-")) {
    struct group* q = getgrgid(getgid());

    check("getgrgid of the group", q && !strcmp(q->gr_name, gname) && q->gr_mem);
    q = getgrnam(gname);
    check("getgrnam of the group", q && q->gr_gid == getgid());
    check("gr_passwd is *", q && !strcmp(q->gr_passwd, "*"));
    check("getgrgid_r of the group", !getgrgid_r(getgid(), &gr, buf, sizeof buf, &g) && g == &gr && !strcmp(gr.gr_name, gname));
    check("getgrgid_r with a small buffer: ERANGE", getgrgid_r(getgid(), &gr, small, sizeof small, &g) == ERANGE && !g);
    int n = 0;

    setgrent();
    while (getgrent())
      n++;
    endgrent();
    check("getgrent lists groups", n > 0);
  }
  errno = 0;
  check("getpwnam of no user: NULL, errno 0", !getpwnam("no-such-user-x") && errno == 0);
  check("getpwuid_r of no user: 0 and NULL", !getpwuid_r(4242424, &pw, buf, sizeof buf, &r) && !r);
  errno = 0;
  check("getgrgid of no group: NULL, errno 0", !getgrgid(4242424) && errno == 0);
  check("getgrnam_r of no group: 0 and NULL", !getgrnam_r("no-such-group-x", &gr, buf, sizeof buf, &g) && !g);
  if (getuid()) {
    errno = 0;
    check("initgroups: EPERM", initgroups("nobody", 0) == -1 && errno == EPERM);
  }
  char* s = getusershell();
  check("getusershell gives a path", s && *s == '/');
  endusershell();
  return fails != 0;
}
