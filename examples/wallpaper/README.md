# Wayland video wallpaper

Build and launch the example from the repository root.

```sh
meson setup build -Dvideo-wallpaper=enabled -Dexamples=true
meson compile -C build video_wallpaper_test
./build/examples/wallpaper/video_wallpaper_test video.mp4
```

For an existing build directory, use `meson configure build -Dvideo-wallpaper=enabled -Dexamples=true`.
The example selects the VA-API render node from the surface's linux-dmabuf v4
`main_device` feedback. If feedback or a corresponding render node is
unavailable, FFmpeg selects the device. Pass a render node as the second
argument to override automatic selection.

Use a seekable local file with a codec supported by the VA-API driver. The
compositor must support xdg-shell, viewporter, and linux-dmabuf, and be able
to import the format and modifier exported by the VA-API device. The example
uses the linux-dmabuf v3 import contract and displays video in an xdg-toplevel
window. It loops video without audio. Close the window or press Ctrl+C to exit.

FFmpeg returns VA-API frames, which libva synchronizes and exports as DMA-BUF
planes. The Wayland client imports the planes as a `wl_buffer` and attaches
it to the window's `wl_surface`. The player waits for both the next video timestamp and the
compositor’s frame callback before submitting another frame. Each submitted buffer retains its decoded
frame until the compositor releases it. The client uses no OpenGL or Vulkan
rendering and makes no CPU copy of the decoded pixels.

## Static images

```sh
meson compile -C build image_wallpaper_test
./build/examples/wallpaper/image_wallpaper_test examples/image/resources/png/pngtest.png
```

Use a PNG, JPEG, or WebP file. The optional second argument overrides the DRM
render node selected from Wayland DMA-BUF feedback. The example submits the
image to the same kind of xdg-toplevel window as the video example. Close the
window or press Ctrl+C to exit.

The existing image loaders decode the file in CPU memory. The example converts
those pixels into the mapped linear GBM BO, including premultiplied alpha
where applicable. It tries `gbm_bo_map` first, then a synchronized DMA-BUF
mapping if the driver cannot map an explicitly linear, single-plane BO. The
same BO is exported to Wayland and displayed without a client-side GL or Vulkan
rendering pass.
