/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:strings"
import "core:testing"

@(private = "file")
Pair :: [2]string

// Parses the pairs in order. Returns the first message, or finish's.
@(private = "file")
run_options :: proc(pairs: []Pair) -> (parse: Config_Parse, config: Machine_Config, message: string) {
	for pair in pairs {
		message = config_option(&parse, pair[0], pair[1])
		if message != "" {
			return
		}
	}
	config, message = config_finish(parse)
	return
}

@(test)
config_default :: proc(t: ^testing.T) {
	parse, config, message := run_options({})
	testing.expect_value(t, config, V1_CONFIG)
	testing.expect_value(t, message, "")
	testing.expect(t, !config_explicit(parse))
}

@(test)
config_v2_minimum :: proc(t: ^testing.T) {
	parse, config, message := run_options({{"--graphics", "v2"}})
	testing.expect_value(t, message, "")
	testing.expect_value(t, config, Machine_Config{2, 65536, 16384, 32768, 16777216})
	testing.expect_value(t, config_device_bytes(config), 53_095_296)
	testing.expect(t, config_explicit(parse))
	_, v1, _ := run_options({{"--graphics", "v1"}})
	testing.expect_value(t, v1, V1_CONFIG)
}

@(test)
config_v2_sizes :: proc(t: ^testing.T) {
	_, config, message := run_options({{"--graphics", "v2"}, {"--vram-mib", "32"}})
	testing.expect_value(t, message, "")
	testing.expect_value(t, config.vram, 33_554_432)
	testing.expect_value(t, config_device_bytes(config), 69_872_512)

	_, config, message = run_options({{"--graphics", "v2"}, {"--tram-input-kib", "512"}, {"--tram-map-kib", "64"}})
	testing.expect_value(t, message, "")
	testing.expect_value(t, config, ORACLE_CONFIG)
	testing.expect_value(t, config_device_bytes(config), 53_603_200)

	_, config, message = run_options({{"--tram-map-kib", "64"}, {"--tram-input-kib", "512"}, {"--graphics", "v2"}})
	testing.expect_value(t, message, "")
	testing.expect_value(t, config, ORACLE_CONFIG)
}

@(test)
config_refusals :: proc(t: ^testing.T) {
	Case :: struct {
		pairs:  []Pair,
		option: string,
	}
	cases := []Case {
		{{{"--graphics", "v3"}}, "--graphics"},
		{{{"--graphics", "v2"}, {"--graphics", "v2"}}, "--graphics"},
		{{{"--tram-input-kib", "64"}}, "--tram-input-kib"},
		{{{"--graphics", "v1"}, {"--vram-mib", "16"}}, "--vram-mib"},
		{{{"--graphics", "v2"}, {"--tram-input-kib", "96"}}, "--tram-input-kib"},
		{{{"--graphics", "v2"}, {"--tram-input-kib", "32"}}, "--tram-input-kib"},
		{{{"--graphics", "v2"}, {"--tram-input-kib", "2048"}}, "--tram-input-kib"},
		{{{"--graphics", "v2"}, {"--tram-map-kib", "8"}}, "--tram-map-kib"},
		{{{"--graphics", "v2"}, {"--tram-output-kib", "512"}}, "--tram-output-kib"},
		{{{"--graphics", "v2"}, {"--vram-mib", "8"}}, "--vram-mib"},
		{{{"--graphics", "v2"}, {"--vram-mib", "512"}}, "--vram-mib"},
		{{{"--graphics", "v2"}, {"--vram-mib", "0"}}, "--vram-mib"},
		{{{"--graphics", "v2"}, {"--vram-mib", "16x"}}, "--vram-mib"},
		{{{"--graphics", "v2"}, {"--vram-mib", ""}}, "--vram-mib"},
		{{{"--graphics", "v2"}, {"--vram-mib", "4294967312"}}, "--vram-mib"},
		{{{"--graphics", "v2"}, {"--vram-mib", "99999999999999999999"}}, "--vram-mib"},
	}
	for c in cases {
		_, _, message := run_options(c.pairs)
		testing.expectf(t, strings.contains(message, c.option), "%v: message %q", c.pairs, message)
	}
	parse: Config_Parse
	testing.expect(t, config_option(&parse, "--graphics", "v3") != "")
	testing.expect(t, !config_explicit(parse))
	testing.expect_value(t, parse.config, Machine_Config{})
}

@(test)
config_text_names_the_selection :: proc(t: ^testing.T) {
	testing.expect_value(t, config_text(V1_CONFIG), "v1")
	testing.expect_value(t, config_text(V2_MIN_CONFIG), "v2 tram 64/16/32 KiB vram 16 MiB")
	testing.expect(t, config_option_name("--vram-mib") && !config_option_name("--ram-mib"))
}
