# Native Python renderer ownership

Construct, render and close on the same thread. Use the context manager or
try/finally. Foreign-thread calls raise; foreign-thread finalization logs an
error and deliberately retains the backend rather than destroying its graphics
context on the wrong thread. This is a misuse fallback, not resource recovery.

MapLibre frames are copied once from the borrowed native callback into owned
storage. Each frame owns its immutable snapshot; memoryview(frame) is read-only
and retains the exporter. Subsequent renders and renderer closure do not
invalidate existing views. image() remains an explicit copying convenience.
Consumers should release old frames promptly. osgEarth does not currently
publish CPU frames. Frame submission is not a guarantee of fresh image delivery.
