# nura-ci: the kernel fork's CI strand

An orphan branch of github.com/hjanetzek/linux with only the CI: `.github/workflows/kernel.yml`
and `nura-ci/` (build script, one `devices/<device>.conf` per device: xiaomi-hermes, samsung-kminilte, samsung-s3ve3g, hardkernel-odroid-n2, raspberrypi-rpi4, google-kukui, google-blueline). It is never merged into a
device branch. `build/<device branch>` branches are the device branch merged with this strand;
pushing one builds the kernel and has nura-builds package it.

    tools/kernel-fork-push.sh linux-xiaomi-hermes-7.3.6      # in nura-builds: (re)makes and pushes build/...

`.github/workflows/rebase-check.yml` (weekly, or by hand: `gh workflow run rebase-check.yml -R
hjanetzek/linux -f device=samsung-s3ve3g`) checks each device's newest branch against the newest
stable release of its series and the next mainline release. It rebases in the runner only (nothing
is pushed) and builds if the rebase is clean. The result goes into the run's summary, and as a
comment on the device's draft PR when the result changes.

Protocol: docs/kernel-fork.md in github.com/hjanetzek/nura-builds.
