import { useEffect } from 'react';
import { useLocation } from 'react-router-dom';

export function usePageMeta(title: string, description: string) {
  useEffect(() => {
    document.title = `${title} | MC3D Remix`;
    document.querySelector('meta[name="description"]')?.setAttribute('content', description);
  }, [title, description]);
}

export function useHashScroll(ready = true) {
  const { hash, pathname } = useLocation();
  useEffect(() => {
    if (!hash || !ready) return;
    let id: string;
    try { id = decodeURIComponent(hash.slice(1)); } catch { return; }
    const frame = requestAnimationFrame(() => {
      const target = document.getElementById(id);
      if (!target) return;
      let parent = target.parentElement;
      while (parent) {
        if (parent instanceof HTMLDetailsElement) parent.open = true;
        parent = parent.parentElement;
      }
      target.scrollIntoView({ block: 'start' });
    });
    return () => cancelAnimationFrame(frame);
  }, [hash, pathname, ready]);
}

export function useMobileViewport() {
  useEffect(() => {
    const viewport = window.visualViewport;
    if (!viewport) return;
    const root = document.documentElement;
    let availableHeight = viewport.height;
    let layoutWidth = window.innerWidth;
    const update = () => {
      const focused = document.activeElement;
      const editing = focused instanceof HTMLInputElement || focused instanceof HTMLTextAreaElement;
      if (window.innerWidth !== layoutWidth) {
        availableHeight = viewport.height;
        layoutWidth = window.innerWidth;
      } else if (!editing) availableHeight = Math.max(availableHeight, viewport.height);
      const keyboardOffset = Math.max(0, window.innerHeight - viewport.height - viewport.offsetTop);
      const keyboardOpen = editing && (keyboardOffset > 120 || availableHeight - viewport.height > 120);
      root.style.setProperty('--visual-viewport-height', `${viewport.height}px`);
      root.style.setProperty('--keyboard-offset', keyboardOpen ? `${keyboardOffset}px` : '0px');
      root.toggleAttribute('data-keyboard-open', keyboardOpen);
      if (keyboardOpen && focused instanceof HTMLElement) {
        const bounds = focused.getBoundingClientRect();
        if (bounds.bottom > viewport.offsetTop + viewport.height || bounds.top < viewport.offsetTop) focused.scrollIntoView({ block: 'nearest' });
      }
    };
    viewport.addEventListener('resize', update);
    viewport.addEventListener('scroll', update);
    document.addEventListener('focusin', update);
    document.addEventListener('focusout', update);
    update();
    return () => {
      viewport.removeEventListener('resize', update);
      viewport.removeEventListener('scroll', update);
      document.removeEventListener('focusin', update);
      document.removeEventListener('focusout', update);
      root.style.removeProperty('--visual-viewport-height');
      root.style.removeProperty('--keyboard-offset');
      root.removeAttribute('data-keyboard-open');
    };
  }, []);
}
