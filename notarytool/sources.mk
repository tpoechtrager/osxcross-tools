# Shared by Makefile and tests/Makefile: the sources of notarytool without
# main.cpp, relative to src/.
LIB_SRCS = \
  program/commands.cpp \
  program/developer-log.cpp \
  program/help.cpp \
  program/message.cpp \
  program/options.cpp \
  program/output.cpp \
  program/program.cpp \
  program/submission-file.cpp \
  program/submit.cpp \
  program/wait.cpp \
  service/client.cpp \
  service/clock.cpp \
  service/developer-log.cpp \
  service/exchange.cpp \
  service/log.cpp \
  service/login.cpp \
  service/upload.cpp \
  service/waiting.cpp
