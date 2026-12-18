#!/bin/sh
# SampleBoot on stock firmware 1.4 and later. With Developer Mode on, the stock
# app offers to run this file when the card goes in, or when it starts again
# after another system; it starts SampleBoot from the autorun folder next to
# it. This file runs only when the user said Yes, so SampleBoot's menu comes
# back even if it already ran since power-on. Firmware 1.3.0.12 ignores this
# file and starts the autorun folder by itself (once per power-on).
rm -f /run/sampleboot.started
exec /bin/sh "$(dirname -- "$0")/autorun/autorun.sh"
