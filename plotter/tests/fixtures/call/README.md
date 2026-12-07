# Call fixtures

Jeff Head slice of wa-creel's On Water call, for tst_calldata. Read only copies; wa-creel is not changed.

Sources: `~/projects/wa-creel/wdfw_creel_data/onwater/latest.json` and `~/projects/wa-creel/static/data/onwater_areas.json`.

- `areas.json`: features with centroid lat 47.72 to 47.78 and lon -122.49 to -122.43 that have a series in the state (5), plus one area id that is in the areas file and absent from the state (`47.6749_122.2167`), as wa-creel drops areas with missing data.
- `state.json`: same top-level keys as latest.json, plus `"available": true, "stale": false`, `wb` removed from every area (the server drops it), `areas` limited to the five kept ids.

Made with a short Python script: load both files, filter the features by the centroid box above, append the first area missing from the state, write both compact.
