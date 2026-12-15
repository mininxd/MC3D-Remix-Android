import * as React from "react";

type IconProps = React.SVGProps<SVGSVGElement>;

/* Custom sharp-cornered motorsport & controller SVG glyphs sized for mobile tap bars */
export function IconHome(props: IconProps) {
  return (
    <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2" strokeLinecap="square" strokeLinejoin="miter" aria-hidden="true" {...props}>
      <path d="M3 11L12 3L21 11" />
      <path d="M5 10V20H19V10" />
      <path d="M9 20V14H15V20" />
    </svg>
  );
}

export function IconDocs(props: IconProps) {
  return (
    <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2" strokeLinecap="square" strokeLinejoin="miter" aria-hidden="true" {...props}>
      <path d="M4 4H14L20 10V20H4V4Z" />
      <path d="M14 4V10H20" />
      <path d="M8 13H16" />
      <path d="M8 16.5H13" />
    </svg>
  );
}

export function IconAbout(props: IconProps) {
  return (
    <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2" strokeLinecap="square" strokeLinejoin="miter" aria-hidden="true" {...props}>
      <rect x="3" y="3" width="18" height="18" />
      <path d="M12 10.5V16.5" />
      <path d="M12 7.5H12.01" />
    </svg>
  );
}

export function IconSearch(props: IconProps) {
  return (
    <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2" strokeLinecap="square" strokeLinejoin="miter" aria-hidden="true" {...props}>
      <circle cx="10.5" cy="10.5" r="6.5" />
      <path d="M15.5 15.5L20.5 20.5" />
    </svg>
  );
}

export function IconCopy(props: IconProps) {
  return (
    <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2" strokeLinecap="square" strokeLinejoin="miter" aria-hidden="true" {...props}>
      <rect x="9" y="9" width="11" height="11" />
      <path d="M5 15H4V4H15V5" />
    </svg>
  );
}

export function IconCheck(props: IconProps) {
  return (
    <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2.2" strokeLinecap="square" strokeLinejoin="miter" aria-hidden="true" {...props}>
      <path d="M4 12.5L9.5 18L20 6" />
    </svg>
  );
}

export function IconClose(props: IconProps) {
  return (
    <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2" strokeLinecap="square" strokeLinejoin="miter" aria-hidden="true" {...props}>
      <path d="M5 5L19 19" />
      <path d="M19 5L5 19" />
    </svg>
  );
}

export function IconFlag(props: IconProps) {
  return (
    <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2" strokeLinecap="square" strokeLinejoin="miter" aria-hidden="true" {...props}>
      <path d="M5 3V21" />
      <path d="M5 4H19L16 9.5L19 15H5" />
    </svg>
  );
}

export function IconGamepad(props: IconProps) {
  return (
    <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2" strokeLinecap="square" strokeLinejoin="miter" aria-hidden="true" {...props}>
      <path d="M4 8H20L21 17L17.5 19L15 15.5H9L6.5 19L3 17L4 8Z" />
      <path d="M8 10.5V13.5" />
      <path d="M6.5 12H9.5" />
      <path d="M16 11H16.01" />
      <path d="M17.5 13H17.51" />
    </svg>
  );
}

export function IconAudio(props: IconProps) {
  return (
    <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2" strokeLinecap="square" strokeLinejoin="miter" aria-hidden="true" {...props}>
      <path d="M4 10H8L13 5V19L8 14H4V10Z" />
      <path d="M16.5 8.5C18 10 18 14 16.5 15.5" />
      <path d="M19.5 6C22 9 22 15 19.5 18" />
    </svg>
  );
}
