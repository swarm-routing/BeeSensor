# Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
# SPDX-License-Identifier: GPL-2.0-only
build_lib_example(
  NAME beesensor-example
  SOURCE_FILES beesensor-example.cc
  LIBRARIES_TO_LINK ${libbeesensor} ${libswarm-core} ${libwifi} ${libmobility} ${libapplications}
                    ${libenergy} ${libflow-monitor}
)
