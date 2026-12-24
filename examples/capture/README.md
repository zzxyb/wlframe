# Wayland live preview

Build with Meson examples enabled and run inside the Wayland session to preview.
The second column of `list` is the source ID. Window identifiers stay stable
while the window is mapped. Use a different output for the preview to avoid
capturing the preview itself.

```sh
meson compile -C build wlf-preview
build/examples/capture/wlf-preview list
build/examples/capture/wlf-preview output X11-1 --with-cursor
build/examples/capture/wlf-preview window "$window_id"
build/examples/capture/wlf-preview output X11-1 --cursor-only
```

The compositor must advertise ext-image-copy-capture-v1 and the corresponding
ext-image-capture-source-v1 manager. Windows also require ext-foreign-toplevel-list-v1.
A cursor-only stream needs a pointer and compositor support for that source.
Moving the pointer can change its position without producing a new image.

## Using a scene buffer

Create a capture with the window backend's display. Enumerate sources with
`wlf_capture_for_each_source`, then call `wlf_capture_start` with a listener.
Submit each frame from the listener with `wlf_capture_frame_present(frame, node)`.
The node keeps a snapshot. The compositor can overwrite the SHM buffer once
the callback returns. Stop and destroy the capture before disconnecting.

The preview uses Pixman and accepts ARGB8888, XRGB8888, ABGR8888 and XBGR8888
SHM buffers. The first frame and buffer changes require a full copy.
Later frames reuse the buffer. The compositor supplies the changed rectangles.
For manual updates, pass a Pixman region in source pixels to
`wlf_scene_buffer_set_buffer_with_damage`. A NULL region refreshes the full
image. An empty region skips updates to an existing compatible image.
The scene maps damage to the destination, includes filter margins, and
clips to visible pixels. Rotated and mirrored inputs currently need a full
CPU transform before the partial texture update.

For high-rate window sources the example pauses new requests while a scene
frame is scheduled and resumes on `frame_done`. The compositor accumulates
damage between requests. See `preview.c` for listener and resize handling.
