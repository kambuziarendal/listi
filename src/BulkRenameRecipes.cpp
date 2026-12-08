// SPDX-License-Identifier: MIT
#include "BulkRenameRecipes.h"
#include "BoundedNameRegex.h"
#include "MessageStore.h"
#include "StoredFields.h"
#include <algorithm>
#include <mutex>

namespace Listi {
namespace {
constexpr uint32 kRecipeFormat = 'br01', kCollectionFormat = 'br02';
constexpr size_t kRecipeLimit = 64;
std::mutex recipeStoreLock;

BMessage EncodeRules(const BulkRenameOptions &rules) {
  if (rules.number && (rules.digits < 1 || rules.digits > 9))
    throw std::runtime_error("Number width must be from 1 to 9.");
  if (rules.musicTemplate && rules.musicTemplate->empty())
    throw std::runtime_error("Enter a music name template.");

  if (rules.regex && !rules.search.empty()) {
    const Listi::BoundedNameRegex pattern(rules.search);
    if (!pattern.Error().empty())
      throw std::runtime_error("Invalid regular expression: " + pattern.Error());
  }

  BMessage message(kRecipeFormat);
  CheckStoredField(message.AddString("find", rules.search.c_str()));
  CheckStoredField(message.AddString("replace", rules.replacement.c_str()));
  if (rules.regex)
    CheckStoredField(message.AddBool("regex", true));
  CheckStoredField(message.AddString("prefix", rules.prefix.c_str()));
  CheckStoredField(message.AddString("suffix", rules.suffix.c_str()));
  CheckStoredField(message.AddBool("number", rules.number));
  CheckStoredField(message.AddBool("mtime", rules.expandDate));
  CheckStoredField(message.AddBool("exifdate", rules.expandCapture));
  CheckStoredField(message.AddUInt32("start", rules.start));
  CheckStoredField(message.AddUInt32("digits", rules.digits));
  CheckStoredField(message.AddBool("fromTags", rules.musicTemplate.has_value()));
  CheckStoredField(message.AddString("template", rules.musicTemplate.value_or("").c_str()));
  return message;
}

BulkRenameOptions DecodeRules(const BMessage &message) {
  BulkRenameOptions rules;
  const char *find, *replace, *prefix, *suffix, *musicTemplate;
  bool fromTags;
  bool regex = false;
  const auto regexStatus = message.FindBool("regex", &regex);
  if (message.what != kRecipeFormat ||
      (regexStatus != B_NAME_NOT_FOUND && regexStatus != B_OK) ||
      message.FindString("find", &find) != B_OK ||
      message.FindString("replace", &replace) != B_OK ||
      message.FindString("prefix", &prefix) != B_OK ||
      message.FindString("suffix", &suffix) != B_OK ||
      message.FindString("template", &musicTemplate) != B_OK ||
      message.FindBool("fromTags", &fromTags) != B_OK ||
      message.FindBool("number", &rules.number) != B_OK ||
      message.FindBool("mtime", &rules.expandDate) != B_OK ||
      message.FindBool("exifdate", &rules.expandCapture) != B_OK ||
      message.FindUInt32("start", &rules.start) != B_OK ||
      message.FindUInt32("digits", &rules.digits) != B_OK ||
      rules.digits < 1 || rules.digits > 9 ||
      (fromTags && !*musicTemplate))
    throw std::runtime_error("Invalid rename recipe.");

  rules.regex = regexStatus == B_OK && regex;
  rules.search = find;
  rules.replacement = replace;
  rules.prefix = prefix;
  rules.suffix = suffix;
  if (fromTags)
    rules.musicTemplate = musicTemplate;
  return rules;
}

std::string RecipeName(std::string name) {
  const auto first = name.find_first_not_of(' ');
  if (first != std::string::npos)
    name = name.substr(first, name.find_last_not_of(' ') - first + 1);
  if (first == std::string::npos || name.size() > 80 ||
      std::any_of(name.begin(), name.end(),
                  [](unsigned char c) { return c < 32 || c == 127; }))
    throw std::runtime_error("Use a recipe name of 1 to 80 bytes without control characters.");
  return name;
}
using RecipeCollection = std::map<std::string, BulkRenameOptions>;

RecipeCollection::iterator RequireCurrentRecipe(RecipeCollection &recipes,
                                                const NamedRenameRecipe &expected) {
  const auto current = recipes.find(expected.name);
  if (current == recipes.end() ||
      !EncodeRules(current->second).HasSameData(EncodeRules(expected.rules), true, true))
    throw std::runtime_error("Recipe changed in another window. Load it again.");
  return current;
}

void SaveRecipeCollection(const std::string &file, const RecipeCollection &recipes) {
  BMessage message(kCollectionFormat);
  for (const auto &[name, rules] : recipes) {
    auto entry = EncodeRules(rules);
    CheckStoredField(entry.AddString("name", name.c_str()));
    CheckStoredField(message.AddMessage("recipe", &entry));
  }
  SaveMessageStore(file, message);
}
} // namespace

void SaveRenameRecipe(const std::string &file, const BulkRenameOptions &rules) {
  auto message = EncodeRules(rules);
  std::lock_guard<std::mutex> lock(recipeStoreLock);
  SaveMessageStore(file, message);
}

BulkRenameOptions LoadRenameRecipe(const std::string &file) {
  const auto message = LoadMessageStore(file, true);
  if (message.what == 'none')
    throw std::runtime_error("No saved rename recipe.");
  return DecodeRules(message);
}

std::map<std::string, BulkRenameOptions> LoadNamedRenameRecipes(const std::string &file) {
  const auto message = LoadMessageStore(file, true);
  if (message.what == 'none')
    return {};
  if (message.what != kCollectionFormat)
    throw std::runtime_error("Invalid named rename recipes.");

  std::map<std::string, BulkRenameOptions> recipes;
  const auto count = StoredCount(message, "recipe", kRecipeLimit);
  for (int32 index = 0; index < count; ++index) {
    const auto entry = StoredItem(message, "recipe", index);
    const char *name;
    if (entry.FindString("name", &name) != B_OK ||
        !recipes.emplace(RecipeName(name), DecodeRules(entry)).second)
      throw std::runtime_error("Invalid named rename recipes.");
  }
  return recipes;
}

NamedRenameRecipe SaveNamedRenameRecipe(const std::string &file, const std::string &name,
                                       const BulkRenameOptions &rules,
                                       const NamedRenameRecipe *expected) {
  auto key = RecipeName(name);
  const auto encoded = EncodeRules(rules);
  auto savedRules = DecodeRules(encoded);
  std::lock_guard<std::mutex> lock(recipeStoreLock);
  auto recipes = LoadNamedRenameRecipes(file);
  if (expected && expected->name == key) {
    RequireCurrentRecipe(recipes, *expected);
  } else if (recipes.count(key)) {
    throw std::runtime_error("That recipe name is in use. Load it before replacing it.");
  } else if (recipes.size() >= kRecipeLimit) {
    throw std::runtime_error("Named rename recipe limit reached (64).");
  }
  recipes.insert_or_assign(key, savedRules);

  SaveRecipeCollection(file, recipes);
  return {std::move(key), std::move(savedRules)};
}

NamedRenameRecipe RenameNamedRecipe(const std::string &file,
                                    const NamedRenameRecipe &expected,
                                    const std::string &newName) {
  const auto key = RecipeName(newName);
  std::lock_guard<std::mutex> lock(recipeStoreLock);
  auto recipes = LoadNamedRenameRecipes(file);
  const auto current = RequireCurrentRecipe(recipes, expected);
  NamedRenameRecipe renamed{key, current->second};
  if (key == expected.name)
    return renamed;
  if (recipes.count(key))
    throw std::runtime_error("That recipe name is already in use.");

  auto entry = recipes.extract(current);
  entry.key() = key;
  recipes.insert(std::move(entry));
  SaveRecipeCollection(file, recipes);
  return renamed;
}
} // namespace Listi
