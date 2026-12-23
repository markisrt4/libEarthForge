"""Direct bindings to native EarthForge."""
from ._native import (
    AltitudeReference as AltitudeReference,
    EntityAltitude as EntityAltitude,
    Entity as Entity,
    Entities as Entities,
    Backend as Backend,
    Frame as Frame,
    RendererCapabilities as RendererCapabilities,
    Renderer as Renderer,
    GeographicPoint as GeographicPoint,
    MapCamera as MapCamera,
    Viewport as Viewport,
    ground_metres_per_pixel as ground_metres_per_pixel,
    valid_point as valid_point,
    PointerPhase as PointerPhase,
    PointerEvent as PointerEvent,
    GestureDelta as GestureDelta,
    GestureRecognizer as GestureRecognizer,
    PointerRelease as PointerRelease,
    PointerInput as PointerInput,
    wheel_zoom as wheel_zoom,
    xinput2_available as xinput2_available,
)

if xinput2_available:
    from ._native import XInput2TouchSource as XInput2TouchSource
