# vendor/

quill links against **`libqsgepaper.so`**, reMarkable's proprietary e-ink
waveform engine. It is **not** included in this repo — it's reMarkable's
copyrighted software, and redistributing it isn't ours to do.

Current official reMarkable SDKs include the matching target library in their
sysroot, and `build.sh` uses that copy by default. Set `QUILL_SDK` to the SDK
root and select the tablet model:

```sh
QUILL_SDK=/path/to/rm-sdk ./build.sh rm2
```

For an older SDK that does not contain the plugin, `build.sh` can use an
untracked personal copy in this directory. Copy it from the target tablet:

```sh
KEY="/path/to/remarkable/private-key"
scp -i "$KEY" \
    root@10.11.99.1:/usr/lib/plugins/scenegraph/libqsgepaper.so vendor/
```

(On some OS versions it lives elsewhere under `/usr/lib` — find it with
`ssh root@10.11.99.1 'find /usr/lib -name libqsgepaper.so'`.)

That fallback remains a personal device copy and must not be committed or
redistributed.
