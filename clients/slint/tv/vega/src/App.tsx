// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: CC0-1.0
import * as React from "react";
import { StyleSheet, View } from "react-native";
import { WebView } from "@amazon-devices/webview";

export const App = () => (
  <View style={styles.container}>
    <WebView
      hasTVPreferredFocus={true}
      source={{ uri: "file:///pkg/assets/web/index.html?kwing-tv=1" }}
      javaScriptEnabled={true}
      domStorageEnabled={true}
    />
  </View>
);

const styles = StyleSheet.create({
  container: { flex: 1 },
});
