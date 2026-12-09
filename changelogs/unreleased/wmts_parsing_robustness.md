# Added

* **Rasters**
    * Dimension values can now be set for WMTS raster layers, with the property `dimensions` of [WmtsRasterProviderParams]($proto).
    * Allow the `REST` WMTS `GetTile` method, as alias to `RESTful`.

# Fixed

* **Rasters**
    * Fixed crash on WMTS raster layers with dimensions.
