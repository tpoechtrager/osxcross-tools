// thread_policy_set and thread_policy_get, with the results of macOS 26. The exit code is the number of the first
// check that fails.
#include <mach/mach.h>
#include <mach/thread_policy.h>
#include <pthread.h>

static int n;
#define CHECK(c) do { n++; if (!(c)) return n; } while (0)

extern kern_return_t thread_policy_get(thread_act_t, thread_policy_flavor_t, thread_policy_t, mach_msg_type_number_t*,
                                       boolean_t*);

static kern_return_t get(thread_port_t t, int flavor, int* v, mach_msg_type_number_t count, boolean_t* def) {
  mach_msg_type_number_t c = count;
  return thread_policy_get(t, flavor, v, &c, def);
}

/* A thread sets a policy and reads it back; NULL when that works. */
static void* one(void* arg) {
  thread_port_t self = pthread_mach_thread_np(pthread_self());
  int a = (int)(long)arg, v[1] = {-1};
  boolean_t def = 0;

  if (get(self, THREAD_AFFINITY_POLICY, v, 1, &def) != KERN_SUCCESS || v[0] != 0 ||
      thread_policy_set(self, THREAD_AFFINITY_POLICY, &a, 1) != KERN_SUCCESS ||
      get(self, THREAD_AFFINITY_POLICY, v, 1, &def) != KERN_SUCCESS || v[0] != a)
    return arg;

  return 0;
}

/* More threads at a time than libevent's thread test has, twice, so that thread numbers are used again. */
static int many(void) {
  pthread_t th[100];
  int bad = 0;

  for (int round = 0; round < 2; round++) {
    for (int i = 0; i < 100; i++)
      if (pthread_create(&th[i], 0, one, (void*)(long)(i + 1)))
        return 1;

    for (int i = 0; i < 100; i++) {
      void* r = 0;
      pthread_join(th[i], &r);
      bad |= r != 0;
    }
  }

  return bad;
}

int main(void) {
  thread_port_t t = pthread_mach_thread_np(pthread_self());
  int v[4] = {0}, rt[4] = {100000, 50000, 80000, 1}, a = 3, p = 5, e = 0;
  boolean_t def = 0;

  CHECK(get(t, THREAD_EXTENDED_POLICY, v, 1, &def) == KERN_SUCCESS && v[0] == 1 && !def);
  CHECK(get(t, THREAD_TIME_CONSTRAINT_POLICY, v, 4, &def) == KERN_SUCCESS && def && v[3] == 1 && v[1] > 0);
  CHECK(thread_policy_set(t, THREAD_AFFINITY_POLICY, &a, 1) == KERN_SUCCESS);
  def = 0;
  CHECK(get(t, THREAD_AFFINITY_POLICY, v, 1, &def) == KERN_SUCCESS && v[0] == 3 && !def);
  CHECK(thread_policy_set(t, THREAD_PRECEDENCE_POLICY, &p, 1) == KERN_SUCCESS);
  CHECK(get(t, THREAD_PRECEDENCE_POLICY, v, 1, &def) == KERN_SUCCESS && v[0] == 5);
  CHECK(thread_policy_set(t, THREAD_EXTENDED_POLICY, &e, 1) == KERN_SUCCESS);
  CHECK(get(t, THREAD_EXTENDED_POLICY, v, 1, &def) == KERN_SUCCESS && v[0] == 0 && !def);
  CHECK(thread_policy_set(t, THREAD_TIME_CONSTRAINT_POLICY, rt, 4) == KERN_SUCCESS);
  CHECK(get(t, THREAD_TIME_CONSTRAINT_POLICY, v, 4, &def) == KERN_SUCCESS && v[0] == 100000 && v[2] == 80000 && !def);
  CHECK(get(t, THREAD_EXTENDED_POLICY, v, 1, &def) == KERN_SUCCESS && v[0] == 1 && def);
  def = 1;
  CHECK(get(t, THREAD_PRECEDENCE_POLICY, v, 1, &def) == KERN_SUCCESS && v[0] == 0);
  CHECK(thread_policy_set(t, 99, &a, 1) == KERN_INVALID_ARGUMENT);
  CHECK(thread_policy_set(t, THREAD_AFFINITY_POLICY, &a, 0) == KERN_INVALID_ARGUMENT);
  CHECK(thread_policy_set(MACH_PORT_NULL, THREAD_AFFINITY_POLICY, &a, 1) == MACH_SEND_INVALID_DEST);
  CHECK(!many());
  return 0;
}
