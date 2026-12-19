// SPDX-License-Identifier: MIT
// Standalone with core/Samba headers: C++17, -ffunction-sections -fdata-sections
// -Wl,--gc-sections -pthread. Run once per argument (availability is cached):
// complete, smbc_getFunctionClosedir, smbc_free_context, smbc_getFunctionClose, nullClose.
#include "../../src/NetworkFile.cpp"
#include <cassert>
#include <iostream>

namespace {
std::string missing;
int created, opened, closed, freed, lookups;
char context, handle;
void *Image(const char *, int) { return &context; }

template<class... Args> void *Setter(void (*)(Args...)) {
  return reinterpret_cast<void *>(+[](Args...) {});
}
void *Symbol(void *, const char *name) {
  ++lookups;
  if (missing == name) return nullptr;
#define SETTER(fn) if (!strcmp(name, #fn)) return Setter(static_cast<decltype(&fn)>(nullptr))
  SETTER(smbc_setOptionUserData);
  SETTER(smbc_setFunctionAuthDataWithContext);
  SETTER(smbc_setTimeout);
  SETTER(smbc_setOptionNoAutoAnonymousLogin);
  SETTER(smbc_setDebug);
#undef SETTER
#define API(fn, impl) if (!strcmp(name, #fn)) return reinterpret_cast<void *>(static_cast<decltype(&fn)>(impl))
  API(smbc_new_context, [] { ++created; return reinterpret_cast<SMBCCTX *>(&context); });
  API(smbc_free_context, [](SMBCCTX *, int) { ++freed; return 0; });
  API(smbc_setOptionProtocols, [](SMBCCTX *, const char *, const char *) -> smbc_bool { return true; });
  API(smbc_init_context, [](SMBCCTX *c) { return c; });
  API(smbc_getFunctionOpendir, [](SMBCCTX *) -> smbc_opendir_fn {
    return [](SMBCCTX *, const char *) { ++opened; return reinterpret_cast<SMBCFILE *>(&handle); };
  });
  API(smbc_getFunctionClosedir, [](SMBCCTX *) -> smbc_closedir_fn {
    if (missing == "nullClose") return nullptr;
    return [](SMBCCTX *, SMBCFILE *) { ++closed; return 0; };
  });
#undef API
  return &context; // Presence only; no other symbol may be called.
}
}
#define dlopen Image
#define dlsym Symbol
#include "../../plugins/net/Plugin.cpp"
#undef dlsym
#undef dlopen

namespace Listi {
const ListiNetPluginV1 *NetPlugin(std::string *) {
  static const auto plugin = [] {
    ListiNetPluginV1 p{};
    p.smbAvailable = SmbAvailable;
    p.smbSymbol = SmbSymbol;
    return p;
  }();
  return &plugin;
}
std::string PluginIssue(Capability) { return {}; }
Connection GetConnection(const std::string &, int64_t) { return {}; }
std::string Location::URL() const { return "smb://fixture/share"; }
}

int main(int argc, char **argv) {
  using namespace Listi;
  assert(argc == 2);
  missing = argv[1];
  const bool complete = missing == "complete", nullClose = missing == "nullClose";
  assert(NetworkAvailable("smb") == (complete || nullClose));
  if (!complete && !nullClose) assert(!SmbSymbol("smbc_new_context"));
  Location location;
  TransferControl control;
  int before = 0;
  std::string issue;
  try {
    SMBSession session(location, control);
    SMBHandle dir(session, location, true);
    before = lookups;
  } catch (const std::runtime_error &e) {
    issue = e.what();
  }
  assert(created == (complete || nullClose) && freed == created);
  assert(opened == complete && closed == opened);
  if (complete) assert(before == lookups && issue.empty());
  else assert(issue.find("Samba") != std::string::npos);
  std::cout << "PASS " << missing << " " << issue << '\n';
}
