#pragma once
#include "earthforge/interfaces/renderer_types.hpp"

namespace earthforge {
/// Camera and terrain heights at the eye in WGS84 ellipsoid metres.
struct SurfaceReadout {
    double altitude_m;
    std::optional<double> mesh_m;
    std::optional<double> source_m;
    double exaggeration;
};

/** @brief Synchronous frame submission on the renderer's owning thread.
 * Construct a ready backend with its native context. Destroy it on that
 * thread before releasing host resources. Implementations own and drain
 * outstanding native work at destruction. No caller cancellation is needed.
 */
class RendererIf {
  public:
    /** @brief Shut down the backend and release its resources. */
    virtual ~RendererIf();

    /** @brief Query support for this backend configuration.
     * @return Capability flags stable for the renderer lifetime.
     */
    virtual RendererCapabilities capabilities() const noexcept = 0;
    /** @brief Retain shared static geometry independently of per-frame overlays.
     * @param snapshot Immutable view or null to clear. @return False for unsupported content.
     */
    bool set_geography(std::shared_ptr<const Geography> snapshot);
    /** @brief Query active feature support after the first frame.
     * @param feature Semantic group. @return Available properties. */
    virtual StyleSupport style_support(MapFeature feature) const noexcept {
        (void)feature;
        return {};
    }
    /** @brief Queue supported properties for the next frame. @param theme Requested overrides.
     * @return False for partial or absent support. */
    bool set_theme(Theme theme);
    /** @brief Inspect styling. @return Requested theme borrowed until replacement. */
    const Theme& theme() const { return theme_; }

    /** @brief Set or disable a raster tile overlay on the owner thread.
     * @param overlay Requested layer state.
     * @return False if invalid or unsupported; true means queued, not downloaded.
     */
    virtual bool set_raster_overlay(const RasterOverlay& overlay) {
        (void)overlay;
        return false;
    }

    /** @brief Project a ground coordinate to the current framebuffer.
     * @param point WGS84 ground coordinate.
     * @return Pixel position or empty when unsupported.
     */
    virtual std::optional<ScreenPoint> project_ground(GeographicPoint point) const {
        (void)point;
        return {};
    }
    /** @brief Resolve a framebuffer pixel to the ground.
     * @param pixel Framebuffer coordinate.
     * @return WGS84 position or empty when unsupported.
     */
    virtual std::optional<GeographicPoint> unproject_ground(ScreenPoint pixel) const {
        (void)pixel;
        return {};
    }

    /** @brief Query support for map camera control.
     * @return Borrowed camera valid until renderer destruction, or null if unsupported.
     */
    virtual CameraIf* camera() noexcept = 0;

    /// Most recent rendered camera sample, if supported.
    virtual std::optional<SurfaceReadout> surface_readout() const { return {}; }

    /** @brief Enumerate native layers in their current order.
     * @return Current native layer states.
     */
    virtual std::vector<NativeLayerState> native_layers() const { return {}; }

    /** @brief Toggle a native geographic layer on the owning thread.
     * @param index Zero-based layer number in the loaded scene.
     * @return True if the layer visibility changed.
     */
    virtual bool toggle_native_layer(unsigned index) {
        (void)index;
        return false;
    }

    /** @brief Query active visual terrain controls on the renderer thread.
     * @return Supported terrain presentation state.
     */
    virtual TerrainPresentation terrain_presentation() const { return {}; }
    /** @brief Set visual elevation visibility; unsupported requests return false.
     * @param visible Requested elevation visibility.
     * @return Whether accepted.
     */
    virtual bool set_elevation_visible(bool visible) {
        (void)visible;
        return false;
    }
    /** @brief Set visual vertical exaggeration within advertised limits.
     * @param scale Dimensionless vertical scale.
     * @return Whether accepted.
     */
    virtual bool set_terrain_exaggeration(double scale) {
        (void)scale;
        return false;
    }

    /** @brief Inspect native globe timings. @return Empty for other backends. */
    virtual std::optional<GlobeStatistics> globe_statistics() const noexcept { return {}; }

    /** @brief Read host-side statistics. @return Snapshot of this renderer's submissions. */
    RenderStatistics statistics() const noexcept { return statistics_; }

    /** @brief Submit a generic inventory directly on the renderer thread.
     * @param viewport Nonzero framebuffer size. @param entities Borrowed for this frame.
     * @param boundaries Optional static geometry. @param layout Group order and visibility.
     * @return Whether the complete frame was submitted.
     */
    bool render_entities(Viewport viewport, const Entities& entities,
                         const BoundaryLayer* boundaries = nullptr, const LayerLayout& layout = {});

    /** @brief Submit one frame using the current camera.
     * @param viewport Nonzero output dimensions in pixels.
     * @param boundaries Borrowed for this call only. Null or empty clears the overlay.
     * @param overlays Borrowed route, aircraft, POI and vehicle state, null to clear.
     * @param layout Layer visibility and back-to-front order.
     * @return False if unsupported, without submitting a partial frame.
     * @throws std::invalid_argument Zero viewport dimension.
     */
    bool render(Viewport viewport, const BoundaryLayer* boundaries = nullptr,
                const Overlays* overlays = nullptr, const LayerLayout& layout = {});

  protected:
    /** @brief Retain the current boundary submission. @return Immutable snapshot or null. */
    std::shared_ptr<const BoundarySnapshot> submitted_boundaries() const noexcept {
        return submitted_boundaries_;
    }
    /** @brief Inspect the retained snapshot. @return Borrowed view or null. */
    const Geography* geography() const { return geography_.get(); }
    /** @brief Resolve shared layer support. @param feature Paint group. @return Supported
     * properties. */
    StyleSupport geographic_support(MapFeature feature) const noexcept;
    /** @brief Include retained feature credits. @param snapshot Optional boundaries. @return
     * Combined text. */
    std::string credits(const BoundarySnapshot* snapshot) const;
    /** @brief Check whether native geographic resources need rebuilding.
     * @param zoom Current map level. @return True on content, theme or LOD change.
     */
    bool geography_changed(double zoom) const;
    /** @brief Mark successful native publication. @param zoom Current map level. */
    void geography_applied(double zoom) { geographic_zoom_ = zoom; }

  private:
    std::shared_ptr<const BoundarySnapshot> submitted_boundaries_;
    std::shared_ptr<const Geography> geography_; ///< Snapshot retained across frames.
    std::array<StyleSupport, feature_names.size()>
        geographic_support_{};       ///< Supported paint channels by feature.
    std::vector<double> thresholds_; ///< Sorted unique zoom transitions for retained geometry.
    std::optional<double> geographic_zoom_; ///< Last published zoom, empty after invalidation.
    /** @brief Prepare common primitives and submit them synchronously.
     * @param viewport Framebuffer dimensions in pixels.
     * @param boundaries Optional borrowed boundary layer.
     * @param overlays Optional legacy presentation state.
     * @param entities Optional generic tracks.
     * @param layout Visibility and stacking order.
     * @return Whether the backend submitted the frame.
     */
    bool render_impl(Viewport viewport, const BoundaryLayer* boundaries, const Overlays* overlays,
                     const Entities* entities, const LayerLayout& layout);
    Theme theme_;                 ///< Requested per-view styling.
    RenderStatistics statistics_; ///< Host submission counters.
    // Owned by this renderer only. Retain one route across frames and share its
    // split geometry between the outline and fill without borrowing scene memory.
    Polyline route_;                       ///< Owned input for route reuse.
    std::vector<Polyline> route_segments_; ///< Date-line splits shared by outline and fill.
    /** @brief Submit a supported frame with common strokes and visible attribution.
     * @param viewport Validated output size.
     * @param boundaries Nonempty snapshot borrowed for this call, or null to clear.
     * @param primitives Ordered borrowed line and marker data.
     * @param boundary_index Insert boundaries before this primitive index.
     * @return True if submitted, false if the backend cannot support the request.
     */
    virtual bool submit_frame(Viewport viewport, const BoundarySnapshot* boundaries,
                              std::span<const OverlayPrimitive> primitives,
                              std::size_t boundary_index) = 0;

  public:
    /** @brief Read on the owner thread. @return Window statistics or zeros if unsupported. */
    virtual PresentationStatistics presentation_statistics() const noexcept { return {}; }
};
} // namespace earthforge
