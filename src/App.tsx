import React from 'react';
import {StyleSheet, Text, View} from 'react-native';

export const App = () => (
  <View style={styles.root}>
    <Text style={styles.title}>Moonlight VegaOS</Text>
  </View>
);

const styles = StyleSheet.create({
  root: {
    flex: 1,
    alignItems: 'center',
    justifyContent: 'center',
    backgroundColor: '#0b0f17',
  },
  title: {color: '#ffffff', fontSize: 48, fontWeight: '600'},
});
