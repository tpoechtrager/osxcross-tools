/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The <asl.h> calls within one process: messages, queries and clients in memory, and the files that a client writes
   to (ASL_OPT_STDERR, asl_add_log_file, asl_add_output_file). There is no log daemon and no message store: what goes
   to no file is dropped, and asl_search finds nothing. */
#include <mrun-fork.h>
#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/* The constants of <asl.h>, whose older versions lack some of the declarations. */
enum { TYPE_MSG = 0, TYPE_QUERY = 1, TYPE_CLIENT = 5 };
enum { LEVEL_NOTICE = 5, LEVEL_DEBUG = 7 };
enum { OPT_STDERR = 1 };
enum { ENCODE_NONE = 0, ENCODE_SAFE = 1 };
#define FILTER_UPTO(level) ((1 << ((level) + 1)) - 1)

struct pair {
  char *key, *value;
  uint32_t op;
};

struct output {
  int fd, filter, encoding;
  char *message_format, *time_format;
};

struct asl_object {
  uint32_t type;
  int references;
  struct pair* pairs;
  uint32_t n_pairs;
  /* clients only */
  char* sender;
  char* facility;
  int filter;
  struct output* outputs;
  uint32_t n_outputs;
};

typedef struct asl_object* asl_t;

/* Guards all objects. A client is meant for one thread, but the default client is shared. */
static volatile int lock;
MRUN_FORK_LOCK(lock, MRUN_RANK_CALLS_OUT);
static struct asl_object default_client = {TYPE_CLIENT, 1, 0, 0, 0, 0, FILTER_UPTO(LEVEL_NOTICE), 0, 0};

static const char* const level_names[] = {"Emergency", "Alert", "Critical", "Error",
                                          "Warning",   "Notice", "Info",    "Debug"};

static struct pair* find(asl_t object, const char* key) {
  for (uint32_t i = 0; i < object->n_pairs; i++)
    if (!strcmp(object->pairs[i].key, key))
      return &object->pairs[i];
  return 0;
}

static int set_pair(asl_t object, const char* key, const char* value, uint32_t op) {
  struct pair* p = find(object, key);
  char* copy = value ? strdup(value) : 0;

  if (value && !copy)
    return -1;
  if (!p) {
    struct pair* grown = realloc(object->pairs, (object->n_pairs + 1) * sizeof *grown);
    char* name = grown ? strdup(key) : 0;

    if (grown)
      object->pairs = grown;
    if (!name) {
      free(copy);
      return -1;
    }
    p = &object->pairs[object->n_pairs++];
    p->key = name;
    p->value = 0;
  }
  free(p->value);
  p->value = copy;
  p->op = op;
  return 0;
}

static void destroy(asl_t object) {
  for (uint32_t i = 0; i < object->n_pairs; i++) {
    free(object->pairs[i].key);
    free(object->pairs[i].value);
  }
  for (uint32_t i = 0; i < object->n_outputs; i++) {
    free(object->outputs[i].message_format);
    free(object->outputs[i].time_format);
  }
  free(object->pairs);
  free(object->outputs);
  free(object->sender);
  free(object->facility);
  free(object);
}

static int add_output(asl_t client, int fd, const char* message_format, const char* time_format, int filter,
                      int encoding) {
  struct output* grown;
  struct output o = {fd, filter, encoding, strdup(message_format ? message_format : "std"),
                     strdup(time_format ? time_format : "lcl")};
  uint32_t i;

  for (i = 0; i < client->n_outputs && client->outputs[i].fd != fd; i++)
    ;
  if (i == client->n_outputs) {
    grown = realloc(client->outputs, (i + 1) * sizeof *grown);
    if (grown) {
      client->outputs = grown;
      client->n_outputs++;
    }
  } else {
    free(client->outputs[i].message_format);
    free(client->outputs[i].time_format);
    grown = client->outputs;
  }
  if (!grown || !o.message_format || !o.time_format) {
    if (grown) {
      client->outputs[i] = client->outputs[--client->n_outputs];
    }
    free(o.message_format);
    free(o.time_format);
    return -1;
  }
  client->outputs[i] = o;
  return 0;
}

asl_t asl_open(const char* ident, const char* facility, uint32_t options) {
  asl_t client = calloc(1, sizeof *client);

  if (!client)
    return 0;
  client->type = TYPE_CLIENT;
  client->references = 1;
  client->filter = FILTER_UPTO(LEVEL_NOTICE);
  client->sender = ident ? strdup(ident) : 0;
  client->facility = facility ? strdup(facility) : 0;
  if (options & OPT_STDERR)
    add_output(client, 2, "std", "lcl", FILTER_UPTO(LEVEL_DEBUG), ENCODE_SAFE);
  return client;
}

asl_t asl_new(uint32_t type) {
  asl_t object;

  if (type == TYPE_CLIENT)
    return asl_open(0, 0, 0);
  if (type != TYPE_MSG && type != TYPE_QUERY) {
    errno = EINVAL;
    return 0;
  }
  object = calloc(1, sizeof *object);
  if (object) {
    object->type = type;
    object->references = 1;
  }
  return object;
}

asl_t asl_retain(asl_t object) {
  if (object && object != &default_client)
    __atomic_add_fetch(&object->references, 1, __ATOMIC_RELAXED);
  return object;
}

void asl_release(asl_t object) {
  if (object && object != &default_client && !__atomic_sub_fetch(&object->references, 1, __ATOMIC_ACQ_REL))
    destroy(object);
}

void asl_free(asl_t object) {
  asl_release(object);
}

void asl_close(asl_t client) {
  asl_release(client);
}

uint32_t asl_get_type(asl_t object) {
  return object ? object->type : 0xffffffffu; /* ASL_TYPE_UNDEF */
}

static int set_locked(asl_t object, const char* key, const char* value, uint32_t op) {
  int r;

  if (!object || !key) {
    errno = EINVAL;
    return -1;
  }
  mrun_lock(&lock);
  r = set_pair(object, key, value, op);
  mrun_unlock(&lock);
  return r;
}

int asl_set(asl_t object, const char* key, const char* value) {
  return set_locked(object, key, value, 0);
}

int asl_set_query(asl_t object, const char* key, const char* value, uint32_t op) {
  return set_locked(object, key, value, op);
}

int asl_unset(asl_t object, const char* key) {
  struct pair* p;

  if (!object || !key) {
    errno = EINVAL;
    return -1;
  }
  mrun_lock(&lock);
  p = find(object, key);
  if (p) {
    free(p->key);
    free(p->value);
    object->n_pairs--;
    memmove(p, p + 1, (size_t)(object->pairs + object->n_pairs - p) * sizeof *p);
  }
  mrun_unlock(&lock);
  return 0;
}

const char* asl_get(asl_t object, const char* key) {
  struct pair* p = object && key ? find(object, key) : 0;

  return p ? p->value : 0;
}

const char* asl_key(asl_t object, uint32_t n) {
  return object && n < object->n_pairs ? object->pairs[n].key : 0;
}

int asl_fetch_key_val_op(asl_t object, uint32_t n, const char** key, const char** value, uint32_t* op) {
  if (!object || n >= object->n_pairs) {
    errno = EINVAL;
    return -1;
  }
  if (key)
    *key = object->pairs[n].key;
  if (value)
    *value = object->pairs[n].value;
  if (op)
    *op = object->pairs[n].op;
  return 0;
}

int asl_set_filter(asl_t client, int filter) {
  int old;

  if (!client)
    client = &default_client;
  old = client->filter;
  client->filter = filter;
  return old;
}

int asl_add_output_file(asl_t client, int fd, const char* message_format, const char* time_format, int filter,
                        int encoding) {
  int r;

  if (fd < 0) {
    errno = EBADF;
    return -1;
  }
  mrun_lock(&lock);
  r = add_output(client ? client : &default_client, fd, message_format, time_format, filter, encoding);
  mrun_unlock(&lock);
  return r;
}

int asl_add_log_file(asl_t client, int fd) {
  return asl_add_output_file(client, fd, "std", "lcl", FILTER_UPTO(LEVEL_DEBUG), ENCODE_SAFE);
}

/* The output of CLIENT that writes to FD, or 0. */
static struct output* find_output(asl_t client, int fd) {
  for (uint32_t i = 0; i < client->n_outputs; i++)
    if (client->outputs[i].fd == fd)
      return &client->outputs[i];
  return 0;
}

int asl_set_output_file_filter(asl_t client, int fd, int filter) {
  struct output* o = find_output(client ? client : &default_client, fd);
  int old = o ? o->filter : 0;

  if (o)
    o->filter = filter;
  return old;
}

int asl_remove_log_file(asl_t client, int fd) {
  struct output* o;

  if (!client)
    client = &default_client;
  mrun_lock(&lock);
  o = find_output(client, fd);
  if (o) {
    free(o->message_format);
    free(o->time_format);
    *o = client->outputs[--client->n_outputs];
  }
  mrun_unlock(&lock);
  return o ? 0 : -1;
}

/* A line under construction. */
struct line {
  char* text;
  size_t length, size;
};

static void append(struct line* line, const char* text, size_t n, int encoding) {
  for (size_t i = 0; i < n; i++) {
    if (line->length + 2 >= line->size) {
      size_t size = line->size ? line->size * 2 : 256;
      char* grown = realloc(line->text, size);

      if (!grown)
        return;
      line->text = grown;
      line->size = size;
    }
    line->text[line->length++] = text[i];
    if (text[i] == '\n' && encoding != ENCODE_NONE)
      line->text[line->length++] = '\t';
  }
}

static void append_string(struct line* line, const char* text, int encoding) {
  if (text)
    append(line, text, strlen(text), encoding);
}

/* The time of MESSAGE in the format of an output: "sec", "utc" or local time. */
static void append_time(struct line* line, asl_t message, const char* format) {
  const char* seconds = asl_get(message, "Time");
  time_t t = seconds ? (time_t)strtoll(seconds, 0, 10) : 0;
  struct tm tm;
  char text[64];

  if (!strcmp(format, "sec")) {
    append_string(line, seconds, ENCODE_NONE);
    return;
  }
  if (!strcmp(format, "utc")) {
    gmtime_r(&t, &tm);
    strftime(text, sizeof text, "%b %e %TZ", &tm);
  } else {
    localtime_r(&t, &tm);
    strftime(text, sizeof text, "%b %e %T", &tm);
  }
  append_string(line, text, ENCODE_NONE);
}

/* One key of a custom format, "$Name" or "$(Name)". */
static void append_key(struct line* line, asl_t message, const struct output* o, const char* name, size_t n) {
  char key[128];

  if (n >= sizeof key)
    return;
  memcpy(key, name, n);
  key[n] = 0;
  if (!strcmp(key, "Time"))
    append_time(line, message, o->time_format);
  else
    append_string(line, asl_get(message, key), o->encoding);
}

static void write_line(asl_t message, const struct output* o, int level) {
  struct line line = {0, 0, 0};
  const char* f = o->message_format;

  if (!strcmp(f, "std") || !strcmp(f, "bsd")) {
    append_time(&line, message, o->time_format);
    append_string(&line, " ", ENCODE_NONE);
    append_string(&line, asl_get(message, "Host"), o->encoding);
    append_string(&line, " ", ENCODE_NONE);
    append_string(&line, asl_get(message, "Sender"), o->encoding);
    append_string(&line, "[", ENCODE_NONE);
    append_string(&line, asl_get(message, "PID"), o->encoding);
    append_string(&line, "]", ENCODE_NONE);
    if (*f == 's') {
      append_string(&line, " <", ENCODE_NONE);
      append_string(&line, level_names[level], ENCODE_NONE);
      append_string(&line, ">", ENCODE_NONE);
    }
    append_string(&line, ": ", ENCODE_NONE);
    append_string(&line, asl_get(message, "Message"), o->encoding);
  } else if (!strcmp(f, "msg")) {
    append_string(&line, asl_get(message, "Message"), o->encoding);
  } else if (!strcmp(f, "raw")) {
    for (uint32_t i = 0; i < message->n_pairs; i++) {
      append_string(&line, i ? " [" : "[", ENCODE_NONE);
      append_string(&line, message->pairs[i].key, o->encoding);
      append_string(&line, " ", ENCODE_NONE);
      append_string(&line, message->pairs[i].value, o->encoding);
      append_string(&line, "]", ENCODE_NONE);
    }
  } else {
    while (*f) {
      const char* end;

      if (*f != '$') {
        append(&line, f++, 1, ENCODE_NONE);
      } else if (f[1] == '(' && (end = strchr(f + 2, ')'))) {
        append_key(&line, message, o, f + 2, (size_t)(end - f - 2));
        f = end + 1;
      } else {
        for (end = ++f; (*end >= 'A' && *end <= 'Z') || (*end >= 'a' && *end <= 'z'); end++)
          ;
        append_key(&line, message, o, f, (size_t)(end - f));
        f = end;
      }
    }
  }

  append(&line, "\n", 1, ENCODE_NONE);
  if (line.length)
    write(o->fd, line.text, line.length);
  free(line.text);
}

/* Completes a copy of MESSAGE with the keys of CLIENT and those of every message, and writes it to the outputs. TEXT,
   if not 0, becomes the message. */
static int send_message(asl_t client, asl_t message, int level, const char* text) {
  struct asl_object full = {TYPE_MSG, 1, 0, 0, 0, 0, 0, 0, 0};
  char number[32], host[256];
  asl_t sources[2];

  if (!client || client->type != TYPE_CLIENT)
    client = &default_client;
  if (level < 0 || level > LEVEL_DEBUG) {
    errno = EINVAL;
    return -1;
  }
  if (!client->n_outputs)
    return 0;

  snprintf(number, sizeof number, "%lld", (long long)time(0));
  set_pair(&full, "Time", number, 0);
  if (gethostname(host, sizeof host))
    host[0] = 0;
  host[sizeof host - 1] = 0;
  set_pair(&full, "Host", host, 0);
  set_pair(&full, "Sender", client->sender ? client->sender : getprogname(), 0);
  set_pair(&full, "Facility", client->facility ? client->facility : "user", 0);
  snprintf(number, sizeof number, "%d", (int)getpid());
  set_pair(&full, "PID", number, 0);

  mrun_lock(&lock);
  sources[0] = client;
  sources[1] = message;
  for (int s = 0; s < 2; s++)
    for (uint32_t i = 0; sources[s] && i < sources[s]->n_pairs; i++)
      set_pair(&full, sources[s]->pairs[i].key, sources[s]->pairs[i].value, 0);
  snprintf(number, sizeof number, "%d", level);
  set_pair(&full, "Level", number, 0);
  if (text)
    set_pair(&full, "Message", text, 0);
  /* the filter of the client is that of the daemon; each output has its own */
  for (uint32_t i = 0; i < client->n_outputs; i++)
    if (client->outputs[i].filter & (1 << level))
      write_line(&full, &client->outputs[i], level);
  mrun_unlock(&lock);

  for (uint32_t i = 0; i < full.n_pairs; i++) {
    free(full.pairs[i].key);
    free(full.pairs[i].value);
  }
  free(full.pairs);
  return 0;
}

int asl_vlog(asl_t client, asl_t message, int level, const char* format, va_list ap) {
  int error = errno, r;
  const char* s;
  struct line expanded = {0, 0, 0};
  char* text = 0;
  va_list copy;
  int n;

  if (!format)
    return send_message(client, message, level, 0);
  for (s = format; *s; s++) { /* %m is the error of errno */
    if (s[0] == '%' && s[1] == 'm') {
      for (const char* e = strerror(error); *e; e++)
        append(&expanded, *e == '%' ? "%%" : e, *e == '%' ? 2 : 1, ENCODE_NONE);
      s++;
    } else {
      append(&expanded, s, 1, ENCODE_NONE);
      if (s[0] == '%' && s[1] == '%')
        append(&expanded, ++s, 1, ENCODE_NONE);
    }
  }
  append(&expanded, "", 1, ENCODE_NONE);
  va_copy(copy, ap);
  n = expanded.text ? vsnprintf(0, 0, expanded.text, copy) : -1;
  va_end(copy);
  if (n >= 0 && (text = malloc((size_t)n + 1)))
    vsnprintf(text, (size_t)n + 1, expanded.text, ap);
  r = text ? send_message(client, message, level, text) : -1;
  free(text);
  free(expanded.text);
  errno = error;
  return r;
}

int asl_log(asl_t client, asl_t message, int level, const char* format, ...) {
  va_list ap;
  int r;

  va_start(ap, format);
  r = asl_vlog(client, message, level, format, ap);
  va_end(ap);
  return r;
}

int asl_log_message(int level, const char* format, ...) {
  va_list ap;
  int r;

  va_start(ap, format);
  r = asl_vlog(0, 0, level, format, ap);
  va_end(ap);
  return r;
}

int asl_send(asl_t client, asl_t message) {
  const char* level = message ? asl_get(message, "Level") : 0;

  return send_message(client, message, level ? atoi(level) : LEVEL_NOTICE, 0);
}

/* No store: a search finds nothing. */
asl_t asl_search(asl_t client, asl_t query) {
  (void)client;
  (void)query;
  return 0;
}

asl_t aslresponse_next(asl_t response) {
  (void)response;
  return 0;
}

void aslresponse_free(asl_t response) {
  asl_release(response);
}
