import React, {useMemo} from 'react';
import {
  Dimensions,
  PixelRatio,
  ScrollView,
  StyleSheet,
  Text,
  View,
} from 'react-native';

import {Button} from '../components/Button';
import {Focusable} from '../components/Focusable';
import {
  type FocusLinks,
  gridLinks,
  useFocusTarget,
} from '../components/focusLinks';
import {Header} from '../components/Header';
import {Screen} from '../components/Screen';
import {core} from '../state/core';
import {useAppState} from '../state/AppState';
import {
  automaticBitrateMbps,
  BITRATE_CHOICES_MBPS,
  canPlay,
  type FrameRate,
  type Resolution,
  type Sound,
  type VideoFormat,
} from '../state/settings';
import {colors, radius, space, type, s} from '../theme';

interface Props {
  onBack: () => void;
}

export const SettingsScreen = ({onBack}: Props) => {
  const {settings, updateSettings} = useAppState();
  const [backRef, backTarget] = useFocusTarget();
  const [firstRef, , focusFirst] = useFocusTarget();
  // Within a row, Left and Right stop at its ends; Up from the first row
  // goes to Back.
  const inRow = (index: number, count: number, up?: number) =>
    gridLinks(index, count, count, up);
  const bitrateCount = BITRATE_CHOICES_MBPS.length + 1;

  // Asked of this device's decoder, so each Fire TV offers what it can play.
  const canDecode = (
    codec: 'h264' | 'hevc',
    w: number,
    h: number,
    fps: number,
  ) => core.canDecodeVideo(codec, w, h, fps);
  const play4k = (videoFormat: VideoFormat, fps: FrameRate) =>
    canPlay({videoFormat}, canDecode, '4k', fps);
  const can4k = useMemo(
    () => ({
      30: play4k(settings.videoFormat, 30),
      60: play4k(settings.videoFormat, 60),
    }),
    // eslint-disable-next-line react-hooks/exhaustive-deps
    [settings.videoFormat],
  );
  const surroundOnThisDevice = useMemo(() => core.canPlaySurround(), []);
  const hevcOnThisDevice = useMemo(
    () => core.canDecodeVideo('hevc', 1920, 1080, 60),
    [],
  );
  const screen = Dimensions.get('screen');
  const screenHeightPx = Math.round(screen.height * PixelRatio.get());
  const fourKAvailable = can4k[settings.fps];

  const automatic = automaticBitrateMbps(settings.resolution, settings.fps);

  let resolutionNote: string | undefined;
  if (
    !can4k[30] &&
    !can4k[60] &&
    settings.videoFormat === 'h264' &&
    (play4k('auto', 30) || play4k('auto', 60))
  ) {
    resolutionNote =
      '4K needs HEVC on this device: set Video format to Automatic to use it.';
  } else if (!can4k[30] && !can4k[60]) {
    resolutionNote =
      "4K isn't available: this device's video decoder can't play a 4K stream.";
  } else if (!fourKAvailable) {
    resolutionNote =
      '4K is available at 30 fps on this device. Choose 30 fps to use it.';
  } else if (settings.resolution === '4k') {
    resolutionNote =
      '4K is experimental: it needs a fast network and a PC that can encode 4K.' +
      (screenHeightPx < 2160
        ? ' Your TV screen is smaller than 4K, so the picture is scaled down to fit.'
        : '');
  }

  return (
    <Screen>
      <Header
        title="Settings"
        actions={
          <Button
            label="Back"
            onPress={onBack}
            targetRef={backRef}
            links={{down: focusFirst, stop: ['left', 'right']}}
          />
        }
      />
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
                targetRef={index === 0 ? firstRef : undefined}
                links={inRow(index, 3, backTarget)}
                onPress={() => updateSettings({resolution: value})}
              />
            ))}
          </Row>
          <Row label="Frame rate">
            {([30, 60] as FrameRate[]).map((value, index) => (
              <Choice
                key={value}
                links={inRow(index, 2)}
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
            label="Video format"
            note={
              hevcOnThisDevice
                ? 'Automatic uses HEVC when the PC offers it: a sharper picture at the same bitrate. Sunshine sets this under Configuration › Advanced › HEVC Support.'
                : "This device can't play HEVC, so H.264 is always used."
            }>
            {(['auto', 'h264'] as VideoFormat[]).map((value, index) => (
              <Choice
                key={value}
                links={inRow(index, 2)}
                label={value === 'auto' ? 'Automatic' : 'H.264 only'}
                selected={settings.videoFormat === value}
                disabled={value === 'auto' && !hevcOnThisDevice}
                onPress={() =>
                  updateSettings({
                    videoFormat: value,
                    // 4K may only be playable in HEVC on this device.
                    ...(settings.resolution === '4k' &&
                    !play4k(value, settings.fps)
                      ? {resolution: '1080p' as Resolution}
                      : {}),
                  })
                }
              />
            ))}
          </Row>
          <Row
            label="Sound"
            note={
              surroundOnThisDevice
                ? '5.1 sends separate channels to a surround system. TV speakers and stereo soundbars mix them down. Nothing to change on the PC.'
                : "This device's audio output doesn't take 5.1 sound, so stereo is always used."
            }>
            {(['stereo', '5.1'] as Sound[]).map((value, index) => (
              <Choice
                key={value}
                links={inRow(index, 2)}
                label={value === '5.1' ? '5.1 surround' : 'Stereo'}
                selected={settings.sound === value}
                disabled={value === '5.1' && !surroundOnThisDevice}
                onPress={() => updateSettings({sound: value})}
              />
            ))}
          </Row>
          <Row
            label="Bitrate"
            note="Higher looks sharper but needs a stronger network. Lower it if the picture stutters.">
            <Choice
              links={inRow(0, bitrateCount)}
              label={`Auto (${automatic} Mbps)`}
              selected={settings.bitrateMbps === null}
              onPress={() => updateSettings({bitrateMbps: null})}
            />
            {BITRATE_CHOICES_MBPS.map((value, index) => (
              <Choice
                key={value}
                links={inRow(index + 1, bitrateCount)}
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
            onChange={(showStats) => updateSettings({showStats})}
          />
          <Toggle
            label="Quit the game on the PC when the stream ends"
            value={settings.quitAppOnExit}
            onChange={(quitAppOnExit) => updateSettings({quitAppOnExit})}
          />
          <Toggle
            label="Also play sound on the PC"
            value={settings.playAudioOnPc}
            onChange={(playAudioOnPc) => updateSettings({playAudioOnPc})}
          />
        </Section>

        <Section title="About">
          <Text style={styles.about}>Moonlight VegaOS 0.3.0</Text>
          <Text style={styles.aboutMuted}>
            Free software under the GNU GPL version 3. Built on
            moonlight-common-c, Mbed TLS and Opus.
          </Text>
          <Text style={styles.aboutMuted}>
            To end a stream: press Back on the remote, or hold LB + RB + Menu
            (L1 + R1 + Options) on a controller. A tip says so at the start of
            every stream.
          </Text>
        </Section>
      </ScrollView>
    </Screen>
  );
};

const Section = ({
  title,
  children,
}: {
  title: string;
  children: React.ReactNode;
}) => (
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
  links,
  targetRef,
  onPress,
}: {
  label: string;
  selected: boolean;
  disabled?: boolean;
  preferredFocus?: boolean;
  links?: FocusLinks;
  targetRef?: (node: View | null) => void;
  onPress: () => void;
}) => (
  <Focusable
    onPress={onPress}
    disabled={disabled}
    preferredFocus={preferredFocus}
    links={links}
    targetRef={targetRef}
    accessibilityLabel={selected ? `${label}, selected` : label}
    style={[styles.choice, selected && styles.choiceSelected]}
    focusedStyle={
      selected ? styles.choiceSelectedFocused : styles.choiceFocused
    }>
    <Text style={[styles.choiceText, selected && styles.choiceTextSelected]}>
      {label}
    </Text>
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
  <View>
    <Focusable
      onPress={() => onChange(!value)}
      links={{stop: ['left', 'right']}}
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
  </View>
);

const styles = StyleSheet.create({
  content: {paddingBottom: space.xl, maxWidth: s(1500)},
  section: {marginBottom: space.xl},
  sectionTitle: {
    ...type.caption,
    textTransform: 'uppercase',
    letterSpacing: s(2),
    color: colors.accent,
    marginBottom: space.m,
  },
  row: {flexDirection: 'row', marginBottom: space.l},
  rowLabel: {...type.body, width: s(260), paddingTop: s(18)},
  rowBody: {flex: 1},
  choices: {flexDirection: 'row', flexWrap: 'wrap', gap: space.s},
  choice: {
    height: s(64),
    minWidth: s(100),
    paddingHorizontal: space.s,
    borderRadius: radius.m,
    backgroundColor: colors.surfaceRaised,
    alignItems: 'center',
    justifyContent: 'center',
  },
  choiceFocused: {backgroundColor: colors.surfaceFocused},
  choiceSelected: {backgroundColor: colors.accentStrong},
  choiceSelectedFocused: {backgroundColor: colors.accent},
  choiceText: {fontSize: s(22), fontWeight: '700', color: colors.textMuted},
  choiceTextSelected: {color: colors.text},
  note: {...type.caption, marginTop: space.s},
  toggle: {
    flexDirection: 'row',
    alignItems: 'center',
    minHeight: s(88),
    paddingHorizontal: space.m,
    paddingVertical: space.s,
    marginBottom: space.s,
    borderRadius: radius.m,
    backgroundColor: colors.surface,
  },
  toggleFocused: {backgroundColor: colors.surfaceFocused},
  toggleText: {flex: 1, paddingRight: space.l},
  switch: {
    width: s(76),
    height: s(42),
    borderRadius: s(21),
    padding: s(5),
    backgroundColor: colors.surfaceRaised,
  },
  switchOn: {backgroundColor: colors.accentStrong},
  knob: {
    width: s(32),
    height: s(32),
    borderRadius: s(16),
    backgroundColor: colors.textMuted,
  },
  knobOn: {marginLeft: s(34), backgroundColor: colors.text},
  about: {...type.body},
  aboutMuted: {...type.caption, marginTop: space.s},
});
