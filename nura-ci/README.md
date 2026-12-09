# nura-ci: the kernel fork's CI strand

An orphan branch of github.com/hjanetzek/linux with only the CI: `.github/workflows/kernel.yml`
and `nura-ci/` (build script, one `devices/<device>.conf` per device: xiaomi-hermes, samsung-kminilte, samsung-s3ve3g, hardkernel-odroid-n2, raspberrypi-rpi4). It is never merged into a
device branch. `build/<device branch>` branches are the device branch merged with this strand;
pushing one builds the kernel and has nura-builds package it.

    tools/kernel-fork-push.sh linux-xiaomi-hermes-7.3.6      # in nura-builds: (re)makes and pushes build/...

Protocol: docs/kernel-fork.md in github.com/hjanetzek/nura-builds.
