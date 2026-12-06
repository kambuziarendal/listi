# SFV creation with a leading semicolon (Linux host)

On c334fa61b0646d9e the selection of plain and ;mix failed before a manifest was written. Private patch 46724db6a8dceb6c0f32ef8a9781338c50c73a28321dc95d1b93f6aaa2103e5c writes ./;mix to distinguish the filename from a comment. Create and verify matched both files against Python zlib CRCs; a subsequent content change was detected. Bare comments remained ignored and colon names remained rejected. No Haiku GUI or third-party reader qualification.
