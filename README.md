# hollowlinux
a void-based distro that focuses on maximising privacy and usability, all at once! how amazing

## what actually is this? why is this a thing?

hollowlinux (or simply hollow) is a void linux-based distro that offers an easier installation process, with things like zfs (and in the future certain obsd/fbsd) included natively.

for the short answer as to why: i'm a college student who wanted to make a project that has the potential to benefit someone out there.

for a long answer: <err i'll add this blog post later when i write it>.

## what are the minimum requirements?

* **cpu:** 64-bit intel or amd (`x86_64`) with aes-ni recommended - targeting intel celeron n4000 / n4020 or equivalent (dual-core+)
* **ram:** 2 gb minimum, 4 gb+ recommended (for zfs & smooth desktop use)
* **storage:** 10 gb minimum, 20 gb+ recommended
* **firmware:** 64-bit uefi or legacy bios (32-bit uefi is not supported)
* **usb:** 4 gb+ drive for the live iso

*note: currently tested on amd ryzen 5 3600 (32-bit software works via multilib, 32-bit cpus are not supported for now... but maybe you could help?).*

## how to i download hollow?

download the iso, and either flash it to a usb with something like [balenaetcher](https://etcher.io/), or have a [vtoy](https://www.ventoy.net/en/index.html) usb ready, and simply put the iso onto it.

## why was everything committed all at once?

with the workflow i have setup for myself, it's much easier to sync everything to the public git repo when and where they're ready to be published, as an unfinished file simply urks me.

## is there a hollowlinux community!

yes! while there IS plans for a matrix/irc instance, there's already a discord you can join now: https://discord.gg/jQ8HGZeFGW
