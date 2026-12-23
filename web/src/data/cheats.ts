export interface Cheat {
  code: string;
  aliases: string[];
  category: 'port' | 'native';
  effect: string;
  caseSensitive?: boolean;
}

export const cheats: Cheat[] = [
  { code: 'AMSSRBLHGSHARK', aliases: [], category: 'port', effect: 'Adds $5,000 cash to your Career bankroll.' },
  { code: 'FULLTHROTTLE', aliases: [], category: 'port', effect: 'Automatically regenerates Nitrous (NOS) once depleted.' },
  { code: 'SECRETDEALER', aliases: [], category: 'port', effect: 'Unlocks locked REMIX (Special Edition) cars for purchase in the Showroom.' },
  { code: 'GHOSTTOWN', aliases: ['GENOSIDA'], category: 'port', effect: 'Removes city traffic.' },
  { code: 'ZEROCOST', aliases: [], category: 'port', effect: 'Makes vehicles, parts, and upgrades free in the Garage and Showroom.' },
  { code: 'ARCADE', aliases: [], category: 'port', effect: 'Enables Arcade power-up pickups in normal Career races. In multiplayer, the room host controls this option for all racers.' },
  { code: 'DELIVERY', aliases: [], category: 'port', effect: 'Unlocks all cities in Career mode.' },
  { code: 'ONTHEROAD', aliases: [], category: 'native', effect: 'Disables vehicle damage.' },
  { code: 'HYPERAGRO', aliases: [], category: 'native', effect: 'Increases Agro special impact force and physics aggression.' },
  { code: 'ALLIN', aliases: [], category: 'native', effect: 'Forces Zone special ability on any vehicle.' },
  { code: 'DFENS', aliases: [], category: 'native', effect: 'Forces Agro special ability on any vehicle.' },
  { code: 'Rjnr', aliases: [], category: 'native', effect: 'Forces Roar special ability on any vehicle.', caseSensitive: true },
  { code: 'ROADTRIP', aliases: ['CROSSCOUNTRY', 'URBANSPRAWL'], category: 'native', effect: 'Unlocks all cities in Arcade mode.' },
  { code: 'KUBMIR', aliases: [], category: 'native', effect: 'Adds $1 to Career cash.' },
  { code: 'RIMBUK', aliases: [], category: 'native', effect: 'Subtracts $1 from Career cash.' },
  { code: 'TRYTHISATHOME', aliases: [], category: 'native', effect: 'Equips the Flaming Skull driver head.' },
  { code: 'GETHEADJ', aliases: ['GETHEAD0'], category: 'native', effect: 'Equips the Smiley driver head.' },
  { code: 'GETHEADK', aliases: ['GETHEAD1'], category: 'native', effect: 'Equips the Pumpkin driver head.' },
  { code: 'GETHEADL', aliases: ['GETHEAD2'], category: 'native', effect: 'Equips the Bunny driver head.' },
  { code: 'GETHEADM', aliases: ['GETHEAD3'], category: 'native', effect: 'Equips the Snowman driver head.' },
];
