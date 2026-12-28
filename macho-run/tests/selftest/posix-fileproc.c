/* BSD file and process calls, getgrouplist, hstrerror, shm_open and the Mach calls on the own task, which CPython
   imports. The output is that of macOS 26. */
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <unistd.h>
#include <netdb.h>
#include <mach/mach.h>

/* <mach/mach_vm.h> of the iOS SDKs refuses to be included. */
typedef mach_vm_address_t address64; /* 32 bits below iOS 5.0 */
kern_return_t mach_vm_read_overwrite(vm_map_t, address64, address64, address64, address64*);
kern_return_t mach_vm_write(vm_map_t, address64, vm_offset_t, mach_msg_type_number_t);
kern_return_t mach_vm_region(vm_map_t, address64*, address64*, vm_region_flavor_t, vm_region_info_t,
                             mach_msg_type_number_t*, mach_port_t*);
int getgrouplist(const char*, int, int*, int*);
ssize_t preadv(int, const struct iovec*, int, off_t); /* older SDKs do not declare them */
ssize_t pwritev(int, const struct iovec*, int, off_t);
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
static void check(const char* w, long r) { printf("%s: %ld errno %d\n", w, r, r == -1 ? errno : 0); }
int main(void) {
  char dir[] = "/tmp/fileproc.XXXXXX";
  if (!mkdtemp(dir) || chdir(dir))
    return 1;
  int fd = open("oc_f", O_CREAT|O_RDWR, 0644);
  symlink("oc_f", "oc_l");
  check("chflags 0", chflags("oc_f", 0));
  check("chflags missing", chflags("oc_missing", 0));
  check("lchflags 0", lchflags("oc_l", 0));
  check("lchmod file", lchmod("oc_f", 0600));
  struct stat st; stat("oc_f", &st); printf("file mode %o\n", st.st_mode & 0777);
  check("mknod fifo", mknod("oc_p", S_IFIFO|0644, 0));
  stat("oc_p", &st); printf("fifo %d\n", !!S_ISFIFO(st.st_mode));
  check("mknod exists", mknod("oc_p", S_IFIFO|0644, 0));
  check("mknod chr", mknod("oc_c", S_IFCHR|0644, 0));
  sync();
  char a[4]="abc", b[4]="def"; struct iovec v[2]={{a,3},{b,3}};
  check("pwritev", pwritev(fd, v, 2, 2));
  memset(a,0,4); memset(b,0,4);
  check("preadv", preadv(fd, v, 2, 3)); printf("[%s][%s] off %ld\n", a, b, (long)lseek(fd,0,SEEK_CUR));
  check("preadv neg", preadv(fd, v, 2, -1));
  check("pwritev count", pwritev(fd, v, -1, 0));
  check("lockf tlock", lockf(fd, F_TLOCK, 0));
  check("lockf test", lockf(fd, F_TEST, 0));
  check("lockf ulock", lockf(fd, F_ULOCK, 0));
  check("lockf bad", lockf(fd, 77, 0));
  int rfd=open("oc_f",O_RDONLY); check("lockf ro", lockf(rfd, F_LOCK, 0));
  check("nice 0", nice(0)); errno=0; check("nice 5", nice(5)); errno=0; check("nice -5", nice(-5)); check("nice 0", nice(0));
  gid_t g[2]; int n=4; int gl[64]; n=64; struct passwd*pw=getpwuid(getuid());
  int r=getgrouplist(pw->pw_name, pw->pw_gid, gl, &n); printf("getgrouplist %d n>0 %d first is base %d\n", r, n>0, gl[0]==(int)pw->pw_gid);
  n=4; r=getgrouplist("nosuchuser-oc", 4242, gl, &n); printf("nouser %d %d\n", r, gl[0]);
  check("sethostname", sethostname("x", 1));
  for (int i=-2;i<6;i++) printf("hstrerror %d %s\n", i, hstrerror(i));
  char nm[32]; snprintf(nm, sizeof nm, "/oc%d", getpid());
  int s=shm_open(nm, O_CREAT|O_EXCL|O_RDWR, 0600); printf("shm %d flags %d\n", s>=0, fcntl(s,F_GETFD));
  check("shm excl", shm_open(nm, O_CREAT|O_EXCL|O_RDWR, 0600));
  fstat(s,&st); printf("size %lld mode %o\n", (long long)st.st_size, st.st_mode&0777);
  check("ftruncate", ftruncate(s, 100)); fstat(s,&st); printf("size at least 100 %d\n", st.st_size>=100);
  int s2=shm_open(nm, O_RDWR); char*m=mmap(0,100,PROT_READ|PROT_WRITE,MAP_SHARED,s,0); char*m2=mmap(0,100,PROT_READ,MAP_SHARED,s2,0); strcpy(m,"shared"); printf("map %s\n", m2);
  check("shm unlink", shm_unlink(nm)); check("shm unlink again", shm_unlink(nm)); check("shm open gone", shm_open(nm, O_RDWR));
  check("shm long", shm_open("/abcdefghijklmnopqrstuvwxyzabcdef", O_CREAT|O_RDWR, 0600));
  char nm2[32]; snprintf(nm2, sizeof nm2, "ocn%d", getpid()); printf("shm noslash %d\n", shm_open(nm2, O_CREAT|O_RDWR, 0600) >= 0); shm_unlink(nm2);
  mach_port_t t; kern_return_t k=task_for_pid(mach_task_self(), getpid(), &t); printf("task_for_pid self %d %d\n", k, t==mach_task_self());
  k=task_for_pid(mach_task_self(), 1, &t); printf("task_for_pid 1 %d\n", k);
  address64 ad=(address64)a; char out[4]={0}; address64 got=0;
  k=mach_vm_read_overwrite(mach_task_self(), ad, 3, (address64)out, &got); printf("read %d %llu %d\n", k, (unsigned long long)got, !memcmp(out,a,3));
  k=mach_vm_read_overwrite(mach_task_self(), 16, 3, (address64)out, &got); printf("read bad %d\n", k);
  k=mach_vm_write(mach_task_self(), ad, (vm_offset_t)"xy", 2); printf("write %d %c%c\n", k, a[0], a[1]);
  k=mach_vm_write(mach_task_self(), 16, (vm_offset_t)"xy", 2); printf("write bad %d\n", k);
  address64 q=ad; address64 sz; vm_region_basic_info_data_64_t bi; mach_msg_type_number_t c=VM_REGION_BASIC_INFO_COUNT_64; mach_port_t obj;
  k=mach_vm_region(mach_task_self(), &q, &sz, VM_REGION_BASIC_INFO_64, (vm_region_info_t)&bi, &c, &obj);
#if defined(__i386__) || defined(__arm__) /* natively the host makes readable memory of a 32-bit process executable */
  bi.protection &= ~VM_PROT_EXECUTE;
#endif
  printf("region %d in %d prot %d max %d off %d\n", k, q<=ad && ad<q+sz, bi.protection, bi.max_protection, bi.offset==0);
  q=~(address64)0-0x100000; k=mach_vm_region(mach_task_self(), &q, &sz, VM_REGION_BASIC_INFO_64, (vm_region_info_t)&bi, &c, &obj); printf("region end %d\n", k);
  unlink("oc_f"); unlink("oc_l"); unlink("oc_p");
  chdir("/");
  rmdir(dir);
  pid_t group = setpgrp();
  printf("setpgrp %d\n", group == getpid() && getpgrp() == getpid());
  return 0;
}
