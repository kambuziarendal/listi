# Translating Listi

Listi uses Haiku's native localization system (catkeys).

## Adding a new language

1. Copy `locales/en.catkeys` to `locales/<lang>.catkeys` (e.g. `locales/nb.catkeys` for Norwegian Bokmål).
2. Translate each string in the copy. The format is tab-separated: original string, context, comment, translation.
3. Replace the fourth column (initially identical to the first) with your translation.
4. Submit a pull request with your catkeys file.

## Building with translations

The build system picks up all `.catkeys` files in `locales/`. Run `make` as usual.

## Updating the template

After adding new translatable strings, regenerate the English template:

```
make -C src catkeys
```

This updates `locales/en.catkeys`. Merge new entries into existing translations.
