# Vendored Archipelago client stack

Header-only libraries used by `src/archipelago/net`, built as C++17 (websocketpp does not compile as C++20).

| Directory    | Project                               | Version                  | Licence |
|--------------|---------------------------------------|--------------------------|---------|
| apclientpp   | https://github.com/black-sliver/apclientpp | commit 6b28cc1 (2026-10-10) | MIT |
| wswrap       | https://github.com/black-sliver/wswrap     | commit aeba7ac (2026-01-14), 1.03.00 | MIT |
| websocketpp  | https://github.com/zaphoyd/websocketpp     | 0.8.1                    | BSD-3-Clause |
| asio         | https://think-async.com/Asio               | 1.12.2 (standalone)      | BSL-1.0 |

websocketpp and asio are the versions apclientpp's author pairs in ap-soeclient, which are known to work together.
