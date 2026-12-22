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

This creates `smc_util.exe`.

### Port-I/O dependency

Download the **x64 InpOut binaries** from
<https://www.highrez.co.uk/downloads/inpout32/> and copy `InpOutx64.dll` beside
`smc_util.exe`. Use the x64 DLL, not `InpOut32.dll`. The DLL contains the
corresponding kernel driver and installs/opens it when first loaded; run the
utility from an **Administrator command prompt** for the first run.

InpOut is legacy software and is no longer actively maintained. Its author
reports testing through Windows 10 and says Windows 11 is untested. Windows
security policy may prevent its driver from loading. Review the driver source
and trust the package before installing it: port-I/O drivers grant privileged
hardware access.

### Test

Start with a read-only query:

```
smc_util.exe -k FNum -r
smc_util.exe -k "#KEY" -r
```

The usual `-l`, `-f`, `-k`, `-r`, and `-w` options are supported. Do not try
`tdm_on.bat` or other writes until a read-only query succeeds. Close other SMC
utilities while testing so they do not interfere with SMC transactions.

`tdm_on.bat` and `tdm_off.bat` invoke `smc_util.exe` from the same directory.

 _Note_: This was tested on a mid-2010 27" iMac running Yosemite and Ubuntu 16.04. Any other model/OS combo might behave differently.
 