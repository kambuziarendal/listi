# Applying a saved size rule to a static collection

Installed Haiku build d56a72ed16faaf67 saved four content-search hits directly as a collection. After Quit and manual reopening, the saved inclusive 32–64 byte rule selected the 32- and 64-byte originals. The Files action receiver confirmed their identities and order; neither adjacent out-of-range hit nor either 48-byte control was delivered. After Remember selection and another restart, the receiver got the same pair without reapplying the rule.

All six originals were unchanged. Five native suites and 62 self-checks passed. This covers a local static collection, not live updates, competitor parity or all of M2.
