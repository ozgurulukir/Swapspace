![logo](doc/logo.svg)

# Swapspace - dynamic swap manager for Linux

**N.B. If you want suspend and resume to work you will still need a static
swapfile!**

## Where to start

If you cloned this repo be sure to run `autoreconf -i` to make the configure script.
If you downloaded a tarball from github the configure script should be there
already.
For detailed installation instructions see `INSTALL`, but it usually just
boils down to:

```bash
./configure --sysconfdir=/etc --localstatedir=/var --prefix=/usr && make && make install
```

`make install` automatically installs the systemd unit file `swapspace.service`
to `/usr/lib/systemd/system/`. For SysVinit systems, install `swapspace.lsbinit`
to `/etc/init.d/swapspace`.

If you installed to a non-standard location (not `/usr`), you'll
have to update these init scripts to use the correct location.

The installation procedure creates a directory `/var/lib/swapspace`
(or rather whatever you set `localstatedir` to in `configure`), which must be
accessible to the system's superuser (root) only; granting any kind of access
for this directory to an untrusted user constitutes a serious security hole.
As of version 1.16, swapspace will enforce correct permissions on this
directory.

### Testing

Unit tests are provided using the [Check](https://libcheck.github.io/check/) framework
across 4 test suites (61 tests total):

- `tests/test_swaps.c` (`swaps.c`): 13 tests covering swapfile validation, `/proc/swaps` parsing, caching, retirement, and retirable selection.
- `tests/test_state.c` (`state.c`): 16 tests covering the state machine, timer, and adaptive cooldown.
- `tests/test_memory.c` (`memory.c`): 15 tests covering `/proc/meminfo` parsing, elasticity, target calculation, and config setters.
- `tests/test_opts.c` (`opts.c`): 17 tests covering config items, `read_config`, and `read_cmdline`.

Install `libcheck-dev` and build/run:

```bash
for t in test_swaps test_state test_memory test_opts; do
  gcc -g -O2 -I. -I../src -DVARPREFIX='"/var"' -DETCPREFIX='"/etc"' \
    $(pkg-config --cflags check) "tests/$t.c" -o "tests/$t" \
    $(pkg-config --libs check) -lm && "./tests/$t"
done
```

## What it does for you

This is a system daemon for the Linux kernel that eliminates the need for large,
fixed swap partitions.

Usually when you install a GNU/Linux system, it sets up a swap partition on
disk. The swap partition serves as virtual memory, so you may need a lot of it.
But you can't store data there, so you don't want to sacrifice too much disk
space. And it's not always easy, or safe, to change its size afterwards!

Running swapspace solves that problem. You no longer need a large swap
partition. You can even do without the whole thing. The program manages swap
files for you. These work just like partitions, except they're normal files.
You can add more when you need them, or delete some when you want the disk space
back. And that is exactly what swapspace does. It constantly monitors your
system's virtual-memory needs and manages a pool of swap files accordingly.

With swapspace you can install GNU/Linux in one single big partition, without
regrets later about picking the wrong size. Your system can handle the
occasional memory-intensive task, without eating up disk space that you'll never
get back.

### Enhanced features in this build

This fork includes several improvements over the original swapspace:

**Adaptive cooldown** — The base cooldown time (default 600s) auto-adjusts based
on system stability. If swap files are allocated shortly after being freed
(indicating thrashing), the cooldown extends by up to 1.5x (max 1200s). When the
system stabilizes, it decays back toward the base value.

**SMART retirement** — When freeing swap space, the least-used swapfile is
chosen first (based on `/proc/swaps` usage counters), minimizing the number of
pages that must be read back during `swapoff`.

**Thrashing detection** — Monitors `/proc/vmstat` `pswpin`/`pswpout` deltas. If
heavy swap-in (>100 pages/sec) without matching swap-out is detected, new
allocation is halted and swapspace enters "diet" mode until pressure eases.
Existing swapfiles are preserved.

**`/proc/swaps` caching** — Avoids re-reading `/proc/swaps` multiple times within
the same clock tick, reducing unnecessary I/O during allocation/deallocation
loops.

**Bug fixes** — Fixed signed/unsigned overflow in `write_data`, eliminated
recursion in `alloc_swapfile` (loop with min_swapsize guard), corrected
`retire_swapfile` ordering (overwrite before unlink in paranoid mode), and fixed
restart behavior so active swapfiles are not deleted on daemon restart.

Swapspace is made available for use under the GNU General Public License (GPL).
See the file COPYING for an open copyright license.

Copyright (C) 2005, 2006 Software Industry Promotion Agency (SIPA), Thailand.

Copyright (C) 2010, 2012 Jeroen T. Vermeulen.

Written by Jeroen T. Vermeulen.

Maintained by Jacob Adams.

## When not to use it

In its current form, swapspace is probably not a good choice for systems that
need to remain responsive at all times. Depending on the system and the
circumstances, the creation of a large new swapfile can take as long as half a
minute and occupy quite a lot of the system's attention. The program minimizes
the impact, but it wouldn't be very useful if it never created any swapfiles at
all!

The slowdown happens in operating-system code, so there isn't much we can do
about it. It would help if the kernel were able to extend a swap file that's
already in use. But that is of course the price you pay for virtual memory:
slower but cheaper. If your system is too slow because there's not enough
memory, the ultimate answer is still: try to use less or buy more!

That said, the enhancements in this build (adaptive cooldown, SMART retirement,
and thrashing detection) make swapspace significantly more HDD-friendly than the
original. By avoiding large single-file allocations and detecting/responding to
memory pressure patterns, the system remains more responsive under load.

## Debian packaging

A full Debian packaging setup is included in the `debian/` directory. To build
a `.deb` package:

    dpkg-buildpackage -us -uc -b

The resulting packages will be placed in the parent directory. The package
includes systemd service integration, init.d script, man page, and proper
conffile handling for `/etc/swapspace.conf`.

## See also

Home page: https://github.com/ozgurulukir/Swapspace

Old Home page: http://pqxx.org/development/swapspace/

You'll find a manual under "doc" in the source tree. Read it with:

    man -l doc/swapspace.8

For the technical details of the algorithm used to allocate swapfiles,
see `doc/technicaldetails.md`

For a comparison with other swapspace managers, see `doc/comparison.md`
