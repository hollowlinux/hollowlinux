# Hollow kernel source

Hollow's kernel is upstream Linux **v6.18.62** (stable tree, git.kernel.org) plus the patches in `patches/`.
`template` is the Void `xbps-src` template that builds it (`srcpkgs/linux6.18-hollow`), `files/` holds the kernel config and build helpers.

- `patches/hollow-tree.patch`: Hollow tree changes (includes the `security/prism` LSM)
- `patches/000*.patch`: x86 ia32 runtime gate, module requester env, LSM count
- `patches/fix-*.patch`, `fixdep-largefile.patch`: musl/ccache build fixes
- `files/x86_64-dotconfig-custom`: the shipped kernel `.config`

Build: drop this folder into a void-packages checkout as `srcpkgs/linux6.18-hollow`, then provide your own
module signing key at `files/hollow-signing.pem` (the real key is private and not published), and run `./xbps-src pkg linux6.18-hollow`.
