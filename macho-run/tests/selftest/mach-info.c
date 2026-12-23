/* host_info, host_statistics(64), host_processor_info, task_info and thread_info. CPUS is the number of CPUs that
   the program may use; MEMKB the host's MemTotal. */
#include <mach/mach.h>
#include <mach/mach_host.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sysctl.h>
#include <sys/time.h>
#include <unistd.h>

static int fails;

#define CHECK(cond)                                           \
  do {                                                        \
    if (!(cond)) {                                            \
      printf("mach-info: line %d: %s\n", __LINE__, #cond);    \
      fails++;                                                \
    }                                                         \
  } while (0)

static unsigned long long us(time_value_t t) {
  return (unsigned long long)t.seconds * 1000000 + (unsigned)t.microseconds;
}

int main(void) {
  host_t host = mach_host_self();
  int cpus = getenv("CPUS") ? atoi(getenv("CPUS")) : 1;
  mach_msg_type_number_t count;
  volatile unsigned long long sink = 0;

#if !defined(__ARM64_ARCH_8_32__) && !defined(__ARM_ARCH_7K__)
  {
    host_basic_info_data_t b;
    long long memsize = 0;
    size_t len = sizeof memsize;

    count = HOST_BASIC_INFO_COUNT;
    CHECK(host_info(host, HOST_BASIC_INFO, (host_info_t)&b, &count) == KERN_SUCCESS && count == HOST_BASIC_INFO_COUNT);
    CHECK(b.max_cpus == cpus && b.avail_cpus == cpus && b.logical_cpu == cpus && b.logical_cpu_max == cpus);
    CHECK(b.physical_cpu >= 1 && b.physical_cpu <= cpus && b.physical_cpu_max == b.physical_cpu);
    sysctlbyname("hw.memsize", &memsize, &len, 0, 0);
    CHECK(b.max_mem == (unsigned long long)memsize && b.memory_size > 0);
    CHECK((cpu_type_t)b.cpu_type != 0);
    count = 1;
    CHECK(host_info(host, HOST_BASIC_INFO, (host_info_t)&b, &count) == KERN_FAILURE);
    count = HOST_BASIC_INFO_COUNT;
    CHECK(host_info(host, 12345, (host_info_t)&b, &count) == KERN_INVALID_ARGUMENT);
  }
#endif

  {
    vm_statistics64_data_t v;
    vm_statistics_data_t v32;

    count = HOST_VM_INFO64_COUNT;
    CHECK(host_statistics64(host, HOST_VM_INFO64, (host_info64_t)&v, &count) == KERN_SUCCESS);
    CHECK(count == HOST_VM_INFO64_COUNT);
    CHECK(v.free_count > 0 && v.active_count > 0 && v.wire_count > 0);
    count = HOST_VM_INFO_COUNT;
    CHECK(host_statistics(host, HOST_VM_INFO, (host_info_t)&v32, &count) == KERN_SUCCESS && v32.free_count > 0);
  }

  {
    host_cpu_load_info_data_t a, b;
    unsigned long long ta = 0, tb = 0;

    count = HOST_CPU_LOAD_INFO_COUNT;
    CHECK(host_statistics(host, HOST_CPU_LOAD_INFO, (host_info_t)&a, &count) == KERN_SUCCESS);
    count = HOST_CPU_LOAD_INFO_COUNT;
    CHECK(host_statistics64(host, HOST_CPU_LOAD_INFO, (host_info64_t)&b, &count) == KERN_SUCCESS);

    for (int i = 0; i < CPU_STATE_MAX; i++) {
      ta += a.cpu_ticks[i];
      tb += b.cpu_ticks[i];
    }

    CHECK(ta > 0 && tb >= ta);
  }

  {
    natural_t n = 0;
    processor_info_array_t info = 0;
    mach_msg_type_number_t icount = 0;

    CHECK(host_processor_info(host, PROCESSOR_CPU_LOAD_INFO, &n, &info, &icount) == KERN_SUCCESS);
    CHECK((int)n == cpus && icount == n * CPU_STATE_MAX && info);
    if (info) {
      unsigned long long t = 0;

      for (unsigned i = 0; i < icount; i++)
        t += (unsigned)info[i];
      CHECK(t > 0);
      CHECK(vm_deallocate(mach_task_self(), (vm_address_t)info, icount * sizeof(int)) == KERN_SUCCESS);
    }

    CHECK(host_processor_info(host, 77, &n, &info, &icount) == KERN_INVALID_ARGUMENT);
  }

  /* CPU time that every kind of accounting sees: the host counts it in ticks of 10 ms */
  {
    struct timeval a, b;

    gettimeofday(&a, 0);
    do {
      for (unsigned long long i = 0; i < 100000ull; i++)
        sink += i * 3;
      gettimeofday(&b, 0);
    } while ((b.tv_sec - a.tv_sec) * 1000 + (b.tv_usec - a.tv_usec) / 1000 < 150);
  }

  {
    task_thread_times_info_data_t tt;
#ifdef MACH_TASK_BASIC_INFO
    mach_task_basic_info_data_t m;
#endif
#ifdef TASK_VM_INFO
    task_vm_info_data_t vm;
#endif

#ifdef MACH_TASK_BASIC_INFO
    count = MACH_TASK_BASIC_INFO_COUNT;
    CHECK(task_info(mach_task_self(), MACH_TASK_BASIC_INFO, (task_info_t)&m, &count) == KERN_SUCCESS);
    CHECK(count == MACH_TASK_BASIC_INFO_COUNT);
    CHECK(m.resident_size > 0 && m.virtual_size >= m.resident_size);
    CHECK(us(m.user_time) > 0);
    count = 1;
    CHECK(task_info(mach_task_self(), MACH_TASK_BASIC_INFO, (task_info_t)&m, &count) == KERN_FAILURE);
    count = MACH_TASK_BASIC_INFO_COUNT;
    CHECK(task_info(mach_task_self(), 9999, (task_info_t)&m, &count) == KERN_INVALID_ARGUMENT);
    count = MACH_TASK_BASIC_INFO_COUNT;
    CHECK(task_info(0, MACH_TASK_BASIC_INFO, (task_info_t)&m, &count) == KERN_INVALID_ARGUMENT);
#endif
#ifdef TASK_VM_INFO
    count = TASK_VM_INFO_COUNT;
    CHECK(task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&vm, &count) == KERN_SUCCESS);
    CHECK(vm.phys_footprint > 0 && vm.resident_size > 0 && vm.page_size == getpagesize());
#endif
    count = TASK_THREAD_TIMES_INFO_COUNT;
    CHECK(task_info(mach_task_self(), TASK_THREAD_TIMES_INFO, (task_info_t)&tt, &count) == KERN_SUCCESS);
    CHECK(us(tt.user_time) > 0);
#ifdef __LP64__
    {
      task_basic_info_64_data_t b;

      count = sizeof b / sizeof(natural_t);
      CHECK(task_info(mach_task_self(), TASK_BASIC_INFO_64, (task_info_t)&b, &count) == KERN_SUCCESS);
      CHECK(b.resident_size > 0);
    }
#else
    {
      task_basic_info_data_t b;

      count = TASK_BASIC_INFO_COUNT;
      CHECK(task_info(mach_task_self(), TASK_BASIC_INFO, (task_info_t)&b, &count) == KERN_SUCCESS);
      CHECK(b.resident_size > 0);
    }
#endif
  }

  {
    thread_basic_info_data_t t;
    thread_t self = mach_thread_self();

    count = THREAD_BASIC_INFO_COUNT;
    CHECK(thread_info(self, THREAD_BASIC_INFO, (thread_info_t)&t, &count) == KERN_SUCCESS);
    CHECK(count == THREAD_BASIC_INFO_COUNT && t.run_state == TH_STATE_RUNNING);
    CHECK(us(t.user_time) > 1000 && us(t.user_time) < 600ull * 1000000);
    count = THREAD_BASIC_INFO_COUNT;
    CHECK(thread_info(self, 9999, (thread_info_t)&t, &count) == KERN_INVALID_ARGUMENT);
  }

  if (!fails)
    puts("mach-info: ok");
  return fails != 0;
}
