# Translating Listi

Listi uses Haiku's native localization system (catkeys).

## Adding a new language

1. Copy `locales/en.catkeys` to `locales/<lang>.catkeys` (e.g. `locales/nb.catkeys` for Norwegian Bokmål).
2. Translate each string in the copy. The format is tab-separated: original string, context, comment, translation.
3. Replace the fourth column (initially identical to the first) with your translation.
4. Submit a pull request with your catkeys file.

## Trying a translation

Packages do not install catalogs yet. To try one on Haiku:

```
mkdir -p ~/config/non-packaged/data/locale/catalogs/x-vnd.Listi
linkcatkeys -s x-vnd.Listi -l nb \
    -o ~/config/non-packaged/data/locale/catalogs/x-vnd.Listi/nb.catalog locales/nb.catkeys
```

Restart Listi with that language preferred in Locale preferences. Not every
string is translatable yet.

## Updating the template

After adding or changing translatable strings, run on Haiku:

```
make catkeys
make check-catkeys
```

`make catkeys` rewrites `locales/en.catkeys`; commit it with the change and
merge new entries into existing translations. `make check-catkeys` fails if the
committed template is stale or cannot be linked into a catalog.

## Rules for strings in code

- Wrap whole sentences and use placeholders such as `%folder%`; do not join
  translated fragments.
- Keep view names, message fields, scripting values, stored values and log text
  in English. For example, `WorkspaceName()` is the `hey` value and
  `WorkspaceTitle()` is what users read.
