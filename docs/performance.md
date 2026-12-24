# Finding out why BTTF is slow on an SGI

A guide to measuring BTTF and sending back a useful report. Follow it yourself, or give it to an AI agent that can
run commands on your machines. It needs BTTF 0.5.0 or newer, and no compiler.

## Rules for an agent

1. **Read this file to the end first.** Then tell the person what you will do.
2. **Change nothing on the SGI without asking.** That means no installing, no system settings, no restarts and no
   processes ended except those you started. Work as an ordinary user, not as root.
3. **Send nothing.** Write the report to a file. The person reads it and decides.
4. **Keep private things out of the report:** web addresses, page titles, typed text, names of people and machines,
   IP addresses, serial numbers and screenshots with personal content. **Never read or show the key**, which is in
   `~/.bttf-client`.
5. **Ask the person to work the browser** (open a page, scroll, play a video) unless you can do that yourself. The
   SGI's screen belongs to them.
6. **Report what you measured, and mark guesses as guesses.** Repeat a surprising number before you believe it.

IRIX is not Linux. Its login shell is often `csh`, so put commands in a file and run it with `sh`. `awk`, `grep`, `sed`
and `ps` lack GNU options, and `ssh`, `python` and `curl` are usually missing.

## 1. Get ready

You need [measure](../package/measure) and [machine-info](../package/machine-info) in one folder on the SGI. If the
client's folder has no `measure`, copy that file next to `machine-info` there, and run `chmod 755 measure`.

Close the browser with File > Exit, and other busy programs too. In the client's folder:

    ./measure start n32-mips3/bttf

This opens the browser as usual, and makes it write down its own timing.

## 2. Measure

Do these in order. Each takes 20 seconds. Keep the window at its usual size, and note that size.

| Do this in the browser | Then run |
|---|---|
| Open https://en.wikipedia.org/wiki/Computer, wait until it has loaded, and leave it alone | `./measure take still` |
| Click on an empty part of the page. Hold the Down arrow key the whole time | `./measure take scroll` |
| Play a video at its normal size, not full screen | `./measure take video` |

Start scrolling or the video a few seconds before the command, and go on until it is done. Measure scrolling twice. If
the two results differ by more than a fifth, something else is busy, so look for that first.

A result looks like this:

    scroll: 17.0 updates/s, 0.21 MB/s, viewer 20.0 ms for each update and 35% of a processor, X 30 to 40%, 20 s

- **updates/s:** how often the picture changed. 15 or more feels smooth for scrolling.
  A still page can show many tiny updates, from a blinking cursor for example. Then MB/s and the processor stay near 0.
- **MB/s:** what came over the network. A 100 Mb network carries about 11 MB/s, a 10 Mb one about 1.
- **viewer:** the part of BTTF that unpacks and draws the picture. With several processors it still uses only one.
- **X:** IRIX's display program, which puts the picture on the screen.

On the server's machine, while the person scrolls and then while the video plays:

    docker stats --no-stream bttf-server

`CPU %` counts 100 for each core. Also note the number of cores and the memory.

## 3. Find the limit

Something is always the slowest part. Take the first line that fits:

| What you see | The limit is probably |
|---|---|
| Viewer and X together near 100%, on an SGI with one processor | The SGI's processor. The larger number says which part |
| Viewer near 100% | The SGI's processor, in unpacking or converting the picture |
| X near 100% | Drawing to the screen |
| MB/s near what the network carries | The network's speed |
| Errors or many collisions in the report's network part, or "half-duplex" | The network's connection, often a setting of the switch |
| The server's `CPU %` near 100 for each of its cores | The server |
| None of these, and scrolling is still slow | Unknown. Say so, and add the numbers |

The page itself can also be slow. If it stutters in an ordinary browser too, choose another.

## 4. Check it with one change

Change **one** thing, measure again under a new name, and change it back. If the guess was right, the numbers move:

| Guess | Change | Example |
|---|---|---|
| SGI's processor or drawing | A smaller window, such as 800x600. A quarter to a third of the picture means less work | `./measure take scroll-800` |
| Unpacking JPEG | Options > Browser Settings, turn off Use JPEG for Moving Pictures, and open the browser again with `measure start` | `./measure take video-exact` |
| Network | A cable straight to the same switch as the server, without Wi-Fi in between | `./measure take scroll-cable` |
| Server | Close other programs there, or give Docker more cores | `./measure take scroll-server` |

`measure start` begins a new set and deletes the last one, so write the report before you use it again.

## 5. Write the report

    ./measure report $HOME/bttf-report.txt

It holds the measurements, the network's errors, and a description of the SGI. Fill in the lines under "Please add",
and say which limit you found and how you checked it. **Read the whole file before you send it.** Then add it to
[Tell us how it runs on your SGI](https://github.com/littlejackal/irix-bttf/issues/17), or open an issue of its own for a
clear problem.

At the end, close the browser with File > Exit, and delete the measurements:

    ./measure clean

They can hold titles of pages that you opened, in `~/.bttf-measure`. Only you can read that folder.

## An example

Scrolling on an O2 with one 200 MHz processor was slow, at 7 updates a second.

1. **Measure:** 0.32 MB/s on a 100 Mb network, so the network had plenty of room. The viewer took 112 ms for each
   update and 73% of the processor, X took 8%.
2. **Find the limit:** the viewer, and not in unpacking, because a scroll sends only a few new lines.
3. **Look closer:** a small test program timed each step. Moving the picture in memory took 86 ms. Letting X
   move it on the screen took 17 ms.
4. **Change one thing:** the viewer now lets X move the picture.
5. **Measure again:** 17 updates a second, 20 ms each.

Steps 1 and 2 are what this guide asks of you. They are what made the rest possible.
