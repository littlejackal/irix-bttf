# Tests at different CPU and memory limits

Runs the browser image under Docker's CPU and memory limits and prints the table used in [the hardware requirements](../../../docs/hardware-requirements.md).

    ./bench.sh

It picks the limits that fit the machine, from 1 core and 1 GB up to 4 cores and 8 GB. It takes about 80 seconds per limit, plus a few more minutes for Speedometer. The table is also saved in `out/`, and problems go to `out/errors.log`.

- `-q` skips Speedometer.
- `-s "1:1g 4:8g"` chooses the limits, as cores and memory.
- `-d HOST:0` draws on a real X display. Hold that machine's lock first. Without it, the browser is drawn on a stand-in display in another container, which takes some CPU time of its own. That matters if the machine has no cores to spare.

## What the columns mean

- **Start**: from `docker run` to the window showing a loaded Wikipedia article.
- **Page load**: the same article with an empty cache. It depends on your internet connection too.
- **fps**: how often a strip of the picture changes on the display, so it counts what the user sees rather than what the browser drew.
- **cores**: average CPU use of the whole container.
- **Memory with 5 tabs**: what the container holds with five real sites open, without file cache. "Ran out" means that Linux killed part of the browser, which usually shows as a crashed tab.
