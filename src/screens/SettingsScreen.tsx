import React, {useMemo} from 'react';
import {Dimensions, PixelRatio, ScrollView, StyleSheet, Text, View} from 'react-native';

import {Button} from '../components/Button';
import {Focusable} from '../components/Focusable';
import {Header} from '../components/Header';
import {Screen} from '../components/Screen';
import {core} from '../state/core';
import {useAppState} from '../state/AppState';
import {
  automaticBitrateMbps,
  BITRATE_CHOICES_MBPS,
  type FrameRate,
  type Resolution,
} from '../state/settings';
import {colors, radius, space, type} from '../theme';

interface Props {
  onBack: () => void;
}

export const SettingsScreen = ({onBack}: Props) => {
  const {settings, updateSettings} = useAppState();

  // Asked of this device's decoder, so each Fire TV offers what it can play.
  const can4k = useMemo(
    () => ({
      30: core.canDecodeVideo('h264', 3840, 2160, 30),
      60: core.canDecodeVideo('h264', 3840, 2160, 60),
    }),
    [],
  );
  const screen = Dimensions.get('screen');
  const screenHeightPx = Math.round(screen.height * PixelRatio.get());
  const fourKAvailable = can4k[settings.fps];

  const automatic = automaticBitrateMbps(settings.resolution, settings.fps);

  let resolutionNote: string | undefined;
  if (!can4k[30] && !can4k[60]) {
    resolutionNote = "4K isn't available: this device's video decoder can't play a 4K stream.";
  } else if (!fourKAvailable) {
    resolutionNote = '4K is available at 30 fps on this device. Choose 30 fps to use it.';
  } else if (settings.resolution === '4k') {
    resolutionNote =
      '4K is experimental: it needs a fast network and a PC that can encode 4K.' +
      (screenHeightPx < 2160
        ? ' Your TV screen is smaller than 4K, so the picture is scaled down to fit.'
        : '');
  }

  return (
    <Screen>
      <Header title="Settings" actions={<Button label="Back" onPress={onBack} />} />
      <ScrollView contentContainerStyle={styles.content}>
        <Section title="Video">
          <Row label="Resolution" note={resolutionNote}>
            {(['720p', '1080p', '4k'] as Resolution[]).map((value, index) => (
              <Choice
                key={value}
                label={value === '4k' ? '4K' : value}
                selected={settings.resolution === value}
                disabled={value === '4k' && !fourKAvailable}
                preferredFocus={index === 0}
                onPress={() => updateSettings({resolution: value})}
              />
            ))}
          </Row>
          <Row label="Frame rate">
            {([30, 60] as FrameRate[]).map(value => (
              <Choice
                key={value}
                label={`${value} fps`}
                selected={settings.fps === value}
                onPress={() =>
                  updateSettings({
                    fps: value,
                    // Keep the choice valid if 4K isn't decodable at this rate.
                    ...(settings.resolution === '4k' && !can4k[value]
                      ? {resolution: '1080p' as Resolution}
                      : {}),
                  })
                }
              />
            ))}
          </Row>
          <Row
            label="Bitrate"
            note="Higher looks sharper but needs a stronger network. Lower it if the picture stutters.">
            <Choice
              label={`Auto (${automatic} Mbps)`}
              selected={settings.bitrateMbps === null}
              onPress={() => updateSettings({bitrateMbps: null})}
            />
            {BITRATE_CHOICES_MBPS.map(value => (
              <Choice
                key={value}
                label={`${value}`}
                selected={settings.bitrateMbps === value}
                onPress={() => updateSettings({bitrateMbps: value})}
              />
            ))}
          </Row>
        </Section>

        <Section title="Stream">
          <Toggle
            label="Show stream statistics"
            note="Frame rate, network delay, decoding time and audio delay, in a corner of the screen."
            value={settings.showStats}
            onChange={showStats => updateSettings({showStats})}
          />
          <Toggle
            label="Quit the game on the PC when the stream ends"
            value={settings.quitAppOnExit}
            onChange={quitAppOnExit => updateSettings({quitAppOnExit})}
          />
          <Toggle
            label="Also play sound on the PC"
            value={settings.playAudioOnPc}
            onChange={playAudioOnPc => updateSettings({playAudioOnPc})}
          />
        </Section>

        <Section title="About">
          <Text style={styles.about}>Moonlight VegaOS 0.1.0</Text>
          <Text style={styles.aboutMuted}>
            Free software under the GNU GPL version 3. Built on moonlight-common-c and Mbed TLS.
          </Text>
          <Text style={styles.aboutMuted}>
            To end a stream: press Back on the remote, or hold View + Menu (Share + Options) on a
            controller.
          </Text>
        </Section>
      </ScrollView>
    </Screen>
  );
};

const Section = ({title, children}: {title: string; children: React.ReactNode}) => (
  <View style={styles.section}>
    <Text style={styles.sectionTitle}>{title}</Text>
    {children}
  </View>
);

const Row = ({
  label,
  note,
  children,
}: {
  label: string;
  note?: string;
  children: React.ReactNode;
}) => (
  <View style={styles.row}>
    <Text style={styles.rowLabel}>{label}</Text>
    <View style={styles.rowBody}>
      <View style={styles.choices}>{children}</View>
      {note ? <Text style={styles.note}>{note}</Text> : null}
    </View>
  </View>
);

const Choice = ({
  label,
  selected,
  disabled,
  preferredFocus,
  onPress,
}: {
  label: string;
  selected: boolean;
  disabled?: boolean;
  preferredFocus?: boolean;
  onPress: () => void;
}) => (
  <Focusable
    onPress={onPress}
    disabled={disabled}
    preferredFocus={preferredFocus}
    accessibilityLabel={selected ? `${label}, selected` : label}
    style={[styles.choice, selected && styles.choiceSelected]}
    focusedStyle={selected ? styles.choiceSelectedFocused : styles.choiceFocused}>
    <Text style={[styles.choiceText, selected && styles.choiceTextSelected]}>{label}</Text>
  </Focusable>
);

const Toggle = ({
  label,
  note,
  value,
  onChange,
}: {
  label: string;
  note?: string;
  value: boolean;
  onChange: (value: boolean) => void;
}) => (
  <Focusable
    onPress={() => onChange(!value)}
    accessibilityLabel={`${label}, ${value ? 'on' : 'off'}`}
    style={styles.toggle}
    focusedStyle={styles.toggleFocused}>
    <View style={styles.toggleText}>
      <Text style={type.body}>{label}</Text>
      {note ? <Text style={styles.note}>{note}</Text> : null}
    </View>
    <View style={[styles.switch, value && styles.switchOn]}>
      <View style={[styles.knob, value && styles.knobOn]} />
    </View>
  </Focusable>
);

const styles = StyleSheet.create({
  content: {paddingBottom: space.xl, maxWidth: 1500},
  section: {marginBottom: space.xl},
  sectionTitle: {
    ...type.caption,
    textTransform: 'uppercase',
    letterSpacing: 2,
    color: colors.accent,
    marginBottom: space.m,
  },
  row: {flexDirection: 'row', marginBottom: space.l},
  rowLabel: {...type.body, width: 260, paddingTop: 18},
  rowBody: {flex: 1},
  choices: {flexDirection: 'row', flexWrap: 'wrap', gap: space.s},
  choice: {
    height: 64,
    minWidth: 120,
    paddingHorizontal: space.m,
    borderRadius: radius.m,
    backgroundColor: colors.surfaceRaised,
    alignItems: 'center',
    justifyContent: 'center',
  },
  choiceFocused: {backgroundColor: colors.surfaceFocused},
  choiceSelected: {backgroundColor: colors.accentStrong},
  choiceSelectedFocused: {backgroundColor: colors.accent},
  choiceText: {fontSize: 22, fontWeight: '700', color: colors.textMuted},
  choiceTextSelected: {color: colors.text},
  note: {...type.caption, marginTop: space.s},
  toggle: {
    flexDirection: 'row',
    alignItems: 'center',
    minHeight: 88,
    paddingHorizontal: space.m,
    paddingVertical: space.s,
    marginBottom: space.s,
    borderRadius: radius.m,
    backgroundColor: colors.surface,
  },
  toggleFocused: {backgroundColor: colors.surfaceFocused},
  toggleText: {flex: 1, paddingRight: space.l},
  switch: {
    width: 76,
    height: 42,
    borderRadius: 21,
    padding: 5,
    backgroundColor: colors.surfaceRaised,
  },
  switchOn: {backgroundColor: colors.accentStrong},
  knob: {width: 32, height: 32, borderRadius: 16, backgroundColor: colors.textMuted},
  knobOn: {marginLeft: 34, backgroundColor: colors.text},
  about: {...type.body},
  aboutMuted: {...type.caption, marginTop: space.s},
});
