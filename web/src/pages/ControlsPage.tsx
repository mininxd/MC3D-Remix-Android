import { Link, useLocation, useNavigate } from 'react-router-dom';
import { PageHeader, SegmentedControl } from '../components/UI';
import { useHashScroll, usePageMeta } from '../lib/hooks';

const touch = [
  ['Steer left / right', 'Steer your car or lean your bike.', 'Switch between buttons and a virtual stick with Steer Mode.'],
  ['Gas', 'Accelerate.', 'Lock Gas can hold acceleration for longer drives.'],
  ['Brake', 'Brake or reverse.', 'Hold for 200 ms to cancel Lock Gas.'],
  ['Handbrake', 'Powerslide or drift.'],
  ['Weight Transfer', 'Two-wheel driving and tight cornering in cars.'],
  ['Burnout', 'Apply gas and handbrake together.'],
  ['Nitro / Turbo', 'Use NOS or Slipstream Turbo.', 'Appears when the relevant boost is available.'],
  ['Special', 'Use Zone, Agro, or Roar.', 'Appears when ready, unless disabled by multiplayer rules.'],
  ['Hydraulics', 'Bounce or use air ride on equipped vehicles.'],
  ['Flash', 'Flash headlights, accept a race, or stage an online race.'],
  ['Camera / Look Back', 'Change the camera or look behind you.'],
  ['Map / Pause', 'Open the city map or pause menu.'],
];

const controller = [
  ['Left Stick', 'Steer or lean your bike.'], ['A', 'Accelerate. Confirm in menus.'],
  ['X', 'Brake or reverse.'], ['RB', 'Handbrake.'], ['LB', 'Weight Transfer.'],
  ['RT', 'NOS or Slipstream Turbo.'], ['LT', 'Look back.'], ['Y', 'Change camera.'],
  ['B', 'Flash headlights. Go back in menus.', 'Tap to create or join an online race room. Hold as host to start.'],
  ['Left Stick click (L3)', 'Use your Special ability.'], ['D-Pad Down', 'Hydraulics on equipped vehicles.'],
  ['Back', 'Open the city map.'], ['Start', 'Pause the game.'], ['Right Stick', 'Choose an online quick-chat message.'],
];

export default function ControlsPage() {
  useHashScroll();
  usePageMeta('Controls', 'Find the touchscreen controls, default controller buttons, and online quick-chat messages.');
  const location = useLocation();
  const navigate = useNavigate();
  const selected = new URLSearchParams(location.search).get('input') === 'controller' || location.hash === '#xbox-and-bluetooth-gamepad' ? 'controller' : 'touch';
  const bindings = selected === 'touch' ? touch : controller;
  return <div className="player-page"><PageHeader title="Choose your controls" description="Use the touchscreen, or connect an Xbox or Bluetooth controller." back="/help" label="Help" />
    <SegmentedControl value={selected} onChange={(value) => navigate(`/help/controls${value === 'controller' ? '?input=controller' : ''}`)} options={[{ value: 'touch', label: 'Touchscreen' }, { value: 'controller', label: 'Controller' }]} label="Control type" />
    <section className="content-card bindings-card"><h2 id={selected === 'touch' ? 'touchscreen-driving' : 'xbox-and-bluetooth-gamepad'}>{selected === 'touch' ? 'Your touch controls' : 'Default controller buttons'}</h2><p>{selected === 'touch' ? 'Driving buttons hide outside gameplay, and the touch HUD fades when a physical controller is active.' : 'Your saved remapping can change these defaults. Check your button and deadzone settings if something feels different.'}</p><dl className="binding-list">{bindings.map(([control, action, note]) => <div key={control}><dt>{control}</dt><dd>{action}{note && <span>{note}</span>}</dd></div>)}</dl></section>
    {selected === 'touch' && <section className="content-card"><h2 id="menus-and-touch-layouts">Make the touch layout fit</h2><p>Open <strong>Options &gt; Touchscreen Options</strong> to move or resize the buttons. Use <strong>Steer Mode</strong> to switch between steering buttons and a stick.</p><p>Menus use the D-Pad and wide OK / Back buttons. The city map adds city-switching controls, and Garage custom colors have brightness controls.</p></section>}
    <details className="disclosure content-card"><summary id="online-quick-chat">Quick chat with other players</summary><p>On a controller, flick the Right Stick up or down to choose a message bank, then rotate to select. On touchscreens, use Quick Chat.</p><div className="table-container" role="region" aria-label="Quick-chat messages" tabIndex={0}><table><thead><tr><th scope="col">Direction</th><th scope="col">RS Up bank</th><th scope="col">RS Down bank</th></tr></thead><tbody>{[['Up', 'Ready to race!', 'Let’s race!'], ['Right', 'Follow me!', 'Good race!'], ['Down', 'Wait up!', 'Rematch?'], ['Left', 'Nice ride!', 'Sorry!']].map(([direction, first, second]) => <tr key={direction}><th scope="row">{direction}</th><td>{first}</td><td>{second}</td></tr>)}</tbody></table></div></details>
    <p className="page-footnote"><Link to="/help/multiplayer">Ready to play with friends?</Link></p>
  </div>;
}
