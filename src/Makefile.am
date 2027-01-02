AM_CFLAGS = --std=gnu99 -Wall -Wextra -DVARPREFIX='"$(localstatedir)"' -DETCPREFIX='"$(sysconfdir)"'

sbin_PROGRAMS = swapspace
swapspace_SOURCES = log.c main.c memory.c bandit.c opts.c predict.c state.c support.c swaps.c

swapspace_LDADD = -lm

noinst_HEADERS = env.h log.h main.h memory.h bandit.h opts.h predict.h state.h support.h swaps.h

noinst_PROGRAMS = hog
hog_SOURCES = hog.c

