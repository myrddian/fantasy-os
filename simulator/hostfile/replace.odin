/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package hostfile

import "core:strings"
import "core:io"
import "core:os"

// Replaces path after every part has reached a successfully closed file in the same directory.
write_replace :: proc(path: string, parts: ..[]byte) -> os.Error {
	parent := os.dir(path)
	file, err := os.create_temp_file("." if parent == "" else parent, ".cons32-output-*")
	if err != nil {
		return err
	}
	// Closing the file can invalidate its name, so keep a local copy.
	temp := strings.clone(os.name(file))
	defer delete(temp)
	defer if err != nil {
		os.remove(temp)
	}

	err = os.chmod(temp, {.Read_User, .Write_User})
	for data in parts {
		if err != nil {
			break
		}
		count: int
		count, err = os.write(file, data)
		if err == nil && count != len(data) {
			err = io.Error.Short_Write
		}
	}
	if err == nil {
		err = os.sync(file)
	}
	close_error := os.close(file)
	if err == nil {
		err = close_error
	}
	if err != nil {
		return err
	}
	err = os.rename(temp, path)
	return err
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
