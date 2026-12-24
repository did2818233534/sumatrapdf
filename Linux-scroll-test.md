# Linux scrolling experiment

This branch preserves the combined local reader build based on c8ee3a6. It predates the individual PRs and includes experimental changes. The separate A/B tests used newer baselines (SumatraPDF 72523f1 and GPUI bdf009e).

## Try the combined version

Use the normal Linux NG build dependencies plus GNU patch and OpenGL development headers (libgl-dev on Ubuntu). The build applies cmd/helper/linux-ui.patch to a copy of the bundled GPUI. No separate GPUI checkout is required.

```sh
git clone --depth 1 --branch linux/scroll-test https://github.com/did2818233534/sumatrapdf.git sumatra-scroll-test
cd sumatra-scroll-test
bun cmd/ng-build.ts -rel SumatraPDF
cfg=$(mktemp -d)
mkdir -p "$cfg/SumatraPDF"
cp linux-scroll-test.txt "$cfg/SumatraPDF/SumatraPDF-settings.txt"
XDG_CONFIG_HOME="$cfg" GPUI_INTERACTION_BENCH=1 out/linux/rel/SumatraPDF -log-to-file "$cfg/frames.log" -zoom "fit width" /path/to/document.pdf
```

Replace the PDF path with a local file. Use an X11 or XWayland session. The sample matches the local high-DPI setup. Set UiScalePercent to 100 on a standard DPI display. For smooth wheel animation set DirectWheel to false. For a rendering comparison start with UseOpenGL, UseXRender and PartialRedraw all false, then enable PartialRedraw, then UseXRender, then UseOpenGL, restarting each time. GLX depends on driver support. This combined build is for hands-on testing. Use the individual branches for isolating changes.
