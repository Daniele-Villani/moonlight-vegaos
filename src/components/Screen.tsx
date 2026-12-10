import React from 'react';
import {StyleSheet, View} from 'react-native';

import {colors, space} from '../theme';

export const Screen = ({children}: {children: React.ReactNode}) => (
  <View style={styles.screen}>{children}</View>
);

const styles = StyleSheet.create({
  screen: {
    flex: 1,
    backgroundColor: colors.background,
    paddingHorizontal: space.screenX,
    paddingVertical: space.screenY,
  },
});
