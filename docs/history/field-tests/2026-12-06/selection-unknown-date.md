# Unknown modification dates in a selection

At c334fa61b0646d9e, a Linux host probe of PaneModel distinguished an undated row from a known Unix epoch timestamp. Selecting all three synthetic rows reported two known dates (1970-01-01 through 1970-01-02 UTC) and flagged unknown dates. Clearing the selection removed the date text. All four count and text checks passed. This exercised the model, not filesystem scanning or GUI rendering.
