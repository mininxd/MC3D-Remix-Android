import type { IconName } from '../components/Icon';

export interface HelpTopic {
  id: string;
  title: string;
  description: string;
  icon: IconName;
  steps: string[];
  related: { label: string; to: string };
}

export const helpTopics: HelpTopic[] = [
  {
    id: 'wont-start', title: 'The game won’t start', description: 'Missing files, storage access, or a setup problem.', icon: 'folder',
    steps: [
      'Open Android’s app settings for MC3D Remix and allow All files access. The game needs this to read its files.',
      'Open the game and use Import .ISO to select your own Xbox game disc image. If you are using an extracted folder, the game files must be directly inside /storage/emulated/0/mc3dr/.',
      'If you can reach the Main Menu, open Options > Verify Files. It checks game assets without changing your saved game options.',
      'Try again with mods disabled. If the problem continues, include your device, Android version, installed release, and any error message in a bug report.',
    ],
    related: { label: 'Follow the setup guide', to: '/help/install' },
  },
  {
    id: 'audio', title: 'Sound crackles or stutters', description: 'Try a different audio setting for your phone.', icon: 'volume',
    steps: [
      'In the game, open Options > Audio Options.',
      'Find Audio Engine at the top of the menu.',
      'Try OpenSL ES or AAudio instead of Auto, and compare them on your phone. The better choice depends on the device.',
    ],
    related: { label: 'More graphics & audio settings', to: '/help/audio' },
  },
  {
    id: 'controller', title: 'My controller feels wrong', description: 'Check the buttons, remapping, and deadzones.', icon: 'gamepad',
    steps: [
      'Check that Android recognizes your controller and that it is connected before you drive.',
      'Check your saved controller remapping and deadzone settings. They can differ from the default layout.',
      'Compare your buttons with the controls guide. You can also use the built-in touchscreen controls.',
    ],
    related: { label: 'See controller buttons', to: '/help/controls?input=controller' },
  },
  {
    id: 'cant-find-friends', title: 'I can’t find my friends', description: 'Check your room name and gameplay cheats.', icon: 'globe',
    steps: [
      'Everyone should open Options > Networking, enable Online Mode, and use the same Room Name.',
      'Gameplay-changing cheats can move you from Public to PublicCheat. Turn those cheats off, or agree on the same custom room name.',
      'Open Networking > Server Status in the game to check your connection, active room, and city player counts.',
    ],
    related: { label: 'How to play with friends', to: '/help/multiplayer' },
  },
  {
    id: 'start-race', title: 'How do we start an online race?', description: 'Tap to join a room. Hold to start as the host.', icon: 'globe',
    steps: [
      'Drive to an optional race circle and tap Flash Headlights to create a room. Its map circle and flare turn green.',
      'Your friends can drive to the green flare and tap Flash Headlights to join.',
      'As the host, hold Flash Headlights when everyone is ready. On the default controller layout, this is the B button.',
      'Wait for the joined racers to finish loading. The game shows a waiting message before the race countdown.',
    ],
    related: { label: 'Read the multiplayer guide', to: '/help/multiplayer' },
  },
  {
    id: 'special-gauge', title: 'My Special meter disappeared online', description: 'Some races turn off specials to keep players in sync.', icon: 'info',
    steps: [
      'Zone changes time locally, so it cannot run consistently for everyone in a live multiplayer race.',
      'If a joined player uses a Zone vehicle or forces Zone, the race turns off specials and hides the meter for everyone.',
      'This is the documented multiplayer rule, not a missing HUD setting.',
    ],
    related: { label: 'Online race rules', to: '/help/multiplayer#arcade-mode-and-specials' },
  },
  {
    id: 'mod-not-working', title: 'A mod isn’t working', description: 'Check its ZIP, enable it, and launch from the mod app.', icon: 'mods',
    steps: [
      'Open MC3DR Mods on your phone. Make sure you imported the mod ZIP and that its switch is on.',
      'Use the launch action at the top of the mod app to open the game with your changes.',
      'Try the mod on its own. Another enabled mod may replace the same files or change the same gameplay setting.',
      'If it still fails, ask the mod author whether it supports your installed game release. Creators should check the manifest, compiled Lua script, and runtime logs.',
    ],
    related: { label: 'How to install a mod', to: '/mods/install' },
  },
];
