/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

package com.facebook.react.modules.network

import android.content.Context
import android.net.Uri
import java.io.IOException
import java.io.InputStream

/** Opens the local URIs that JavaScript passes to the networking, blob and image store modules. */
public fun interface UriStreamOpener {
  @Throws(IOException::class) public fun open(context: Context, uri: Uri): InputStream?

  public companion object {
    /** Lets the host app limit the files that JavaScript can read. */
    @JvmStatic
    @Volatile
    public var instance: UriStreamOpener = UriStreamOpener { context, uri ->
      context.contentResolver.openInputStream(uri)
    }
  }
}
