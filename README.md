# smc_util
Apple System Management Control (SMC) utility

Forked from original smc_util repository, with a couple of other, slightly modified, SMC-related tools:
* powermetrics.d from https://gist.github.com/beltex/acbbeef815a7be938abf
* SmcDumpKey.c from https://www.contrib.andrew.cmu.edu/~somlo/OSXKVM/

# How to use

Chances are you're here because of my [blog post](https://floe.butterbrot.org/matrix/hacking/tdm/) or [SO question](https://stackoverflow.com/questions/43491594/reverse-engineering-the-target-display-mode-on-an-imac/), and want to use this to turn an old iMac running Linux into a display.

_Note_: This was tested on a mid-2010 27" iMac running Yosemite and Ubuntu 16.04. Any other model/OS combo might behave differently.

_Note_: I don't have the iMac I used for this anymore, so I can't test anything, sorry. That being said, the steps to use this are (on Ubuntu and derivatives):

```
sudo apt-get install build-essential

git clone https://github.com/floe/smc_util.git
cd smc_util

gcc -O2 -o SmcDumpKey SmcDumpKey.c -Wall
sudo rmmod applesmc # remove the SMC kernel driver to avoid conflicts

sudo ./tdm_on.sh # enable target display mode
sudo ./tdm_off.sh # disable target display mode
```

__IMPORTANT__: when you run `tdm_on.sh` and it works on your iMac, then the display will switch over to the DP input and you won't have the console anymore. Make sure you have a remote shell open first, or maybe a keyboard hotkey set up, so you can also run `tdm_off.sh` again to switch back to the internal iMac graphics.

## Windows build

The Windows version uses the AppleSMC device exposed by the Apple Boot Camp
driver. It must be run on the Intel Mac itself; it cannot access the SMC of a
different Mac over the display cable.

Open an **x64 Native Tools Command Prompt for Visual Studio**, change to this
directory, and run:

```
build_windows.bat
```

This creates `smc_util.exe`. The `-l`, `-f`, `-k`, `-r`, and `-w` options work
like the macOS utility. For example:

```
smc_util.exe -k MVHR -w 01
smc_util.exe -k MVMR -w 02
```

The AppleSMC driver must be installed and running. Check it from Command Prompt
with `sc query AppleSMC`; if it is installed but stopped, start it from an
elevated Command Prompt with `sc start AppleSMC`. Close other SMC utilities
before running this one. The utility does not install or bundle Apple's driver.

`tdm_on.bat` and `tdm_off.bat` are Windows equivalents of the Linux scripts.
They invoke `smc_util.exe` from the same directory.

**Compatibility note:** this Windows transport uses the `\\.\APPLESMC`
DeviceIoControl interface. It is known from Windows SMC software on later
Intel Macs, but has not been verified against the Boot Camp driver version on
the mid-2010 iMac mentioned above. Apple also states that Target Display Mode
does not support Boot Camp/Windows. Treat this as an experimental workaround,
not a guaranteed Windows feature.

 _Note_: This was tested on a mid-2010 27" iMac running Yosemite and Ubuntu 16.04. Any other model/OS combo might behave differently.
 