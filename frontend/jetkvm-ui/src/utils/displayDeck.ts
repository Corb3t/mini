export type DeckPortBarMode = "always" | "auto" | "hidden";
export type DeckPortBarStyle = "port_labels" | "twin_ports" | "smart_alert" | "link_stats";
export type DeckContrastMode = "standard" | "high" | "night";
export type DeckTraceScaleMode = "60s" | "peak";
export type DeckTraceRangeMode = "60s" | "30s" | "15s";
export type DeckAutoCycleSec = 0 | 10 | 30 | 60;
export type DeckFamilyId = "builtin" | "mac" | "bambu" | "unraid" | "network" | "meticulous";
export type DeckThemeId =
  | "default"
  | "classic"
  | "swiftui"
  | "material"
  | "cyberpunk"
  | "vice_coast"
  | "blueprint"
  | "pixel_grove"
  | "meticulous";

export interface DisplayDeckOptions {
  autoSwitch: boolean;
  portBar: DeckPortBarMode;
  portBarStyle: DeckPortBarStyle;
  autoCycleSec: DeckAutoCycleSec;
  traceScale: DeckTraceScaleMode;
  traceRange: DeckTraceRangeMode;
  contrast: DeckContrastMode;
  eventMask: number;
}

export interface DisplayDeck {
  revision: number;
  customized: boolean;
  activeSlot: number;
  activeView: string;
  activeTheme: DeckThemeId;
  defaultTheme: DeckThemeId;
  transientView?: string;
  views: string[];
  enabledFamilies: string[];
  themes: Record<string, DeckThemeId>;
  viewOpts: Record<string, number>;
  options: DisplayDeckOptions;
}

export interface DisplayDeckUpdate {
  expectedRevision?: number;
  force?: boolean;
  reset?: boolean;
  views?: string[];
  activeView?: string;
  defaultTheme?: DeckThemeId;
  themes?: Record<string, DeckThemeId>;
  viewOpts?: Record<string, number>;
  options?: Partial<DisplayDeckOptions>;
}

export interface DeckViewCatalogEntry {
  slug: string;
  label: string;
  family: DeckFamilyId;
}

export const DECK_FAMILY_LABELS: Record<DeckFamilyId, string> = {
  builtin: "JetKVM",
  mac: "Mac mini",
  bambu: "Bambu X2D",
  unraid: "Unraid Homelab",
  network: "Home Network",
  meticulous: "Meticulous Espresso",
};

export const DECK_THEME_LABELS: Record<DeckThemeId, string> = {
  default: "Inherit Default",
  classic: "Classic",
  swiftui: "SwiftUI",
  material: "Material",
  cyberpunk: "Cyberpunk",
  vice_coast: "Vice Coast",
  blueprint: "Blueprint",
  pixel_grove: "Pixel Grove",
  meticulous: "Meticulous",
};

export const DECK_PORT_STYLE_LABELS: Record<DeckPortBarStyle, string> = {
  port_labels: "Port Labels",
  twin_ports: "Twin Ports",
  smart_alert: "Smart Alert",
  link_stats: "Link Stats",
};

export const DECK_VIEW_CATALOG: readonly DeckViewCatalogEntry[] = [
  { slug: "overview", label: "Overview", family: "builtin" },
  { slug: "ai_ops", label: "AI Ops", family: "builtin" },
  { slug: "network", label: "Network", family: "builtin" },
  { slug: "desk_card", label: "Desk Card", family: "builtin" },
  { slug: "pulse", label: "Mac Pulse", family: "mac" },
  { slug: "twin_dials", label: "Twin Dials", family: "mac" },
  { slug: "channels", label: "Mac Channels", family: "mac" },
  { slug: "traffic", label: "Mac Traffic", family: "mac" },
  { slug: "agent_watch", label: "Agent Watch", family: "mac" },
  { slug: "mosaic", label: "Mac Mosaic", family: "mac" },
  { slug: "bambu_build_plate", label: "Build Plate", family: "bambu" },
  { slug: "bambu_time_dial", label: "Time Dial", family: "bambu" },
  { slug: "bambu_thermals", label: "Thermals", family: "bambu" },
  { slug: "bambu_spool_rack", label: "Spool Rack", family: "bambu" },
  { slug: "bambu_layer_stack", label: "Layer Stack", family: "bambu" },
  { slug: "bambu_job_ticket", label: "Job Ticket", family: "bambu" },
  { slug: "unraid_array_bay", label: "Array Bay", family: "unraid" },
  { slug: "unraid_container_wall", label: "Containers", family: "unraid" },
  { slug: "unraid_airwaves", label: "Airwaves", family: "unraid" },
  { slug: "unraid_load_rings", label: "Load Rings", family: "unraid" },
  { slug: "unraid_topology", label: "Topology", family: "unraid" },
  { slug: "unraid_strip_chart", label: "Strip Chart", family: "unraid" },
  { slug: "home_net_overview", label: "Home Net", family: "network" },
  { slug: "home_net_bands", label: "Wi-Fi Bands", family: "network" },
  { slug: "meticulous_machine", label: "Espresso", family: "meticulous" },
  { slug: "meticulous_dial", label: "Brew Dial", family: "meticulous" },
  { slug: "meticulous_cover", label: "Profile Art", family: "meticulous" },
  { slug: "meticulous_graph", label: "Shot Graph", family: "meticulous" },
  { slug: "meticulous_scale", label: "Cup Scale", family: "meticulous" },
  { slug: "meticulous_glance", label: "At a Glance", family: "meticulous" },
];

const CATALOG_BY_SLUG = new Map<string, DeckViewCatalogEntry>(
  DECK_VIEW_CATALOG.map(entry => [entry.slug, entry]),
);

const VALID_THEMES = new Set<DeckThemeId>([
  "default",
  "classic",
  "swiftui",
  "material",
  "cyberpunk",
  "vice_coast",
  "blueprint",
  "pixel_grove",
  "meticulous",
]);

const ALIAS_TO_SLUG: Record<string, string> = {
  desk_hub: "desk_card",
  mac_pulse: "pulse",
  mac_twin_dials: "twin_dials",
  mac_channels: "channels",
  mac_traffic: "traffic",
  mac_agent_watch: "agent_watch",
  mac_mosaic: "mosaic",
  home_net: "home_net_overview",
  wifi_bands: "home_net_bands",
  espresso: "meticulous_machine",
  brew_dial: "meticulous_dial",
  profile_art: "meticulous_cover",
  shot_graph: "meticulous_graph",
  cup_scale: "meticulous_scale",
  at_a_glance: "meticulous_glance",
};

export function canonicalDeckSlug(slug: unknown): string {
  if (typeof slug !== "string" || slug.includes("\0")) {
    return "";
  }
  return ALIAS_TO_SLUG[slug] ?? slug;
}

export function deckViewLabel(slug: string): string {
  const canonical = canonicalDeckSlug(slug);
  return CATALOG_BY_SLUG.get(canonical)?.label ?? canonical;
}

export function deckViewFamily(slug: string): DeckFamilyId {
  const canonical = canonicalDeckSlug(slug);
  return CATALOG_BY_SLUG.get(canonical)?.family ?? "builtin";
}

export function compatibleThemesForView(slug: string): DeckThemeId[] {
  const fam = deckViewFamily(slug);
  if (fam === "meticulous") {
    return [
      "meticulous",
      "swiftui",
      "material",
      "cyberpunk",
      "vice_coast",
      "blueprint",
      "pixel_grove",
    ];
  }
  return ["classic", "swiftui", "material", "cyberpunk", "vice_coast", "blueprint", "pixel_grove"];
}

export function effectiveThemeForView(deck: DisplayDeck, slug: string): DeckThemeId {
  const canonical = canonicalDeckSlug(slug);
  const compat = compatibleThemesForView(canonical);
  const explicit = deck.themes[canonical];
  if (explicit && explicit !== "default" && compat.includes(explicit)) {
    return explicit;
  }
  if (deckViewFamily(canonical) === "meticulous") {
    return compat.includes(deck.defaultTheme) && deck.defaultTheme !== "classic"
      ? deck.defaultTheme
      : "meticulous";
  }
  return compat.includes(deck.defaultTheme) ? deck.defaultTheme : "classic";
}

function computeEnabledFamilies(views: readonly string[]): string[] {
  const seen = new Set<string>();
  for (const slug of views) {
    const fam = deckViewFamily(slug);
    if (fam !== "builtin") {
      seen.add(fam);
    }
  }
  return ["mac", "bambu", "unraid", "network", "meticulous"].filter(fam => seen.has(fam));
}

const SAFE_SLUG_RE = /^[a-z0-9_]{1,32}$/;

export function normalizeDisplayDeck(raw: DisplayDeck | null | undefined): DisplayDeck {
  const input = raw && typeof raw === "object" ? raw : ({} as Partial<DisplayDeck>);
  const rawViews = Array.isArray(input.views) ? input.views : [];
  const views: string[] = [];
  for (const item of rawViews) {
    if (typeof item !== "string") continue;
    const slug = canonicalDeckSlug(item);
    if (SAFE_SLUG_RE.test(slug) && !views.includes(slug)) {
      views.push(slug);
    }
  }
  if (views.length === 0) {
    views.push("overview");
  }
  const candidateActive = canonicalDeckSlug(
    typeof input.activeView === "string" ? input.activeView : views[0],
  );
  const activeIdx = views.indexOf(candidateActive);
  const fallbackSlot =
    Number.isInteger(input.activeSlot) &&
    (input.activeSlot as number) >= 0 &&
    (input.activeSlot as number) < views.length
      ? (input.activeSlot as number)
      : 0;
  const activeSlot = activeIdx >= 0 ? activeIdx : fallbackSlot;
  const activeView = views[activeSlot];
  const explicitTransient =
    typeof input.transientView === "string" ? canonicalDeckSlug(input.transientView) : "";
  const transientView =
    activeIdx < 0 && CATALOG_BY_SLUG.has(candidateActive)
      ? candidateActive
      : explicitTransient &&
          !views.includes(explicitTransient) &&
          CATALOG_BY_SLUG.has(explicitTransient)
        ? explicitTransient
        : undefined;
  const opts = input.options && typeof input.options === "object" ? input.options : undefined;
  const autoSwitch = opts?.autoSwitch !== false;
  const ac = opts?.autoCycleSec;
  const autoCycleSec: DeckAutoCycleSec = ac === 10 || ac === 30 || ac === 60 ? ac : 0;
  const pb = opts?.portBar;
  const portBar: DeckPortBarMode = pb === "auto" || pb === "hidden" ? pb : "always";
  const pbs = opts?.portBarStyle;
  const portBarStyle: DeckPortBarStyle =
    pbs === "twin_ports" || pbs === "smart_alert" || pbs === "link_stats" ? pbs : "port_labels";
  const ts = opts?.traceScale;
  const traceScale: DeckTraceScaleMode = ts === "peak" ? "peak" : "60s";
  const tr = opts?.traceRange;
  const traceRange: DeckTraceRangeMode = tr === "30s" || tr === "15s" ? tr : "60s";
  const ct = opts?.contrast;
  const contrast: DeckContrastMode = ct === "high" || ct === "night" ? ct : "standard";
  const eventMask =
    typeof opts?.eventMask === "number" && Number.isInteger(opts.eventMask)
      ? opts.eventMask & 0xffff
      : 0x00ff;

  const rawDefault = input.defaultTheme;
  const defaultTheme: DeckThemeId =
    typeof rawDefault === "string" &&
    rawDefault !== "default" &&
    rawDefault !== "meticulous" &&
    VALID_THEMES.has(rawDefault as DeckThemeId)
      ? (rawDefault as DeckThemeId)
      : "classic";

  const themes: Record<string, DeckThemeId> = {};
  if (input.themes && typeof input.themes === "object") {
    for (const [k, v] of Object.entries(input.themes)) {
      const slug = canonicalDeckSlug(k);
      if (
        SAFE_SLUG_RE.test(slug) &&
        typeof v === "string" &&
        VALID_THEMES.has(v as DeckThemeId) &&
        (!CATALOG_BY_SLUG.has(slug) ||
          v === "default" ||
          compatibleThemesForView(slug).includes(v as DeckThemeId))
      ) {
        themes[slug] = v as DeckThemeId;
      }
    }
  }

  const viewOpts: Record<string, number> = {};
  if (input.viewOpts && typeof input.viewOpts === "object") {
    for (const [k, v] of Object.entries(input.viewOpts)) {
      const slug = canonicalDeckSlug(k);
      if (SAFE_SLUG_RE.test(slug) && typeof v === "number" && Number.isInteger(v)) {
        viewOpts[slug] = v & 0xff;
      }
    }
  }

  const normalized: DisplayDeck = {
    revision:
      Number.isInteger(input.revision) && (input.revision as number) >= 0
        ? (input.revision as number)
        : 0,
    customized: Boolean(input.customized),
    activeSlot,
    activeView,
    activeTheme: "classic",
    defaultTheme,
    ...(transientView ? { transientView } : {}),
    views,
    enabledFamilies: computeEnabledFamilies(views),
    themes,
    viewOpts,
    options: {
      autoSwitch,
      portBar,
      portBarStyle,
      autoCycleSec,
      traceScale,
      traceRange,
      contrast,
      eventMask,
    },
  };
  normalized.activeTheme = effectiveThemeForView(normalized, activeView);
  return normalized;
}

export function deckSelectActive(deck: DisplayDeck, slug: string): DisplayDeck {
  const canonical = canonicalDeckSlug(slug);
  if (!CATALOG_BY_SLUG.has(canonical)) return deck;
  const views = deck.views.includes(canonical) ? [...deck.views] : [...deck.views, canonical];
  const activeSlot = views.indexOf(canonical);
  const next: DisplayDeck = {
    ...deck,
    customized: deck.customized || views.length !== deck.views.length,
    activeSlot,
    activeView: canonical,
    activeTheme: effectiveThemeForView(deck, canonical),
    views,
    enabledFamilies: computeEnabledFamilies(views),
  };
  delete next.transientView;
  return next;
}

export function deckMoveView(deck: DisplayDeck, index: number, delta: -1 | 1): DisplayDeck {
  const count = deck.views.length;
  if (count < 2 || index < 0 || index >= count) return deck;
  const target = index + delta;
  if (target < 0 || target >= count) return deck;
  const views = [...deck.views];
  const [moved] = views.splice(index, 1);
  views.splice(target, 0, moved);
  const activeSlot = Math.max(0, views.indexOf(deck.activeView));
  return {
    ...deck,
    customized: true,
    activeSlot,
    activeView: views[activeSlot],
    views,
  };
}

export function deckHideView(deck: DisplayDeck, slug: string): DisplayDeck {
  if (deck.views.length <= 1) return deck;
  const canonical = canonicalDeckSlug(slug);
  const idx = deck.views.indexOf(canonical);
  if (idx < 0) return deck;
  const views = deck.views.filter(item => item !== canonical);
  let activeSlot = views.indexOf(deck.activeView);
  if (activeSlot < 0) {
    activeSlot = idx < views.length ? idx : 0;
  }
  const activeView = views[activeSlot];
  return {
    ...deck,
    customized: true,
    activeSlot,
    activeView,
    activeTheme: effectiveThemeForView(deck, activeView),
    views,
    enabledFamilies: computeEnabledFamilies(views),
  };
}

export function deckShowView(deck: DisplayDeck, slug: string): DisplayDeck {
  const canonical = canonicalDeckSlug(slug);
  if (!CATALOG_BY_SLUG.has(canonical) || deck.views.includes(canonical)) return deck;
  const views = [...deck.views, canonical];
  return {
    ...deck,
    customized: true,
    views,
    enabledFamilies: computeEnabledFamilies(views),
  };
}

export function deckSetViewTheme(deck: DisplayDeck, slug: string, theme: DeckThemeId): DisplayDeck {
  const canonical = canonicalDeckSlug(slug);
  if (!CATALOG_BY_SLUG.has(canonical)) return deck;
  if (theme !== "default" && !compatibleThemesForView(canonical).includes(theme)) return deck;
  const themes = { ...deck.themes, [canonical]: theme };
  const next: DisplayDeck = {
    ...deck,
    customized: true,
    themes,
  };
  next.activeTheme = effectiveThemeForView(next, next.activeView);
  return next;
}

export function deckSetDefaultTheme(deck: DisplayDeck, theme: DeckThemeId): DisplayDeck {
  if (theme === "default" || theme === "meticulous" || !VALID_THEMES.has(theme)) return deck;
  const next: DisplayDeck = {
    ...deck,
    customized: true,
    defaultTheme: theme,
  };
  next.activeTheme = effectiveThemeForView(next, next.activeView);
  return next;
}

export function deckSetOptions(deck: DisplayDeck, patch: Partial<DisplayDeckOptions>): DisplayDeck {
  const options: DisplayDeckOptions = { ...deck.options, ...patch };
  const next: DisplayDeck = {
    ...deck,
    customized: true,
    options,
  };
  if (patch.autoSwitch === false) {
    delete next.transientView;
  }
  return next;
}

export function hiddenViewsByFamily(
  deck: DisplayDeck,
): { family: DeckFamilyId; label: string; entries: DeckViewCatalogEntry[] }[] {
  const enabled = new Set(deck.views.map(canonicalDeckSlug));
  const activeFam = deckViewFamily(deck.activeView);
  const allFams: DeckFamilyId[] = ["unraid", "mac", "bambu", "network", "meticulous", "builtin"];
  const orderedFamilies: DeckFamilyId[] = [
    ...(activeFam !== "builtin" ? [activeFam] : []),
    ...allFams.filter(fam => fam !== activeFam || activeFam === "builtin"),
  ];
  const groups: { family: DeckFamilyId; label: string; entries: DeckViewCatalogEntry[] }[] = [];
  for (const family of orderedFamilies) {
    const entries = DECK_VIEW_CATALOG.filter(
      entry => entry.family === family && !enabled.has(entry.slug),
    );
    if (entries.length > 0) {
      groups.push({ family, label: DECK_FAMILY_LABELS[family], entries });
    }
  }
  return groups;
}

export type DeckRpcResult =
  | { ok: true; deck: DisplayDeck }
  | { ok: false; conflict: boolean; error: string };

export interface DeckWriterIo {
  send: (payload: DisplayDeckUpdate) => Promise<DeckRpcResult>;
  reload: () => Promise<DisplayDeck | null>;
  show: (deck: DisplayDeck) => void;
  succeeded: (message?: string) => void;
  failed: (error: string) => void;
}

export interface DeckWriter {
  read: (deck: DisplayDeck) => void;
  writeDeck: (next: DisplayDeck) => void;
  resetDefaults: () => void;
  resetChannel: () => void;
}

export function createDeckWriter(io: DeckWriterIo): DeckWriter {
  let stored: DisplayDeck | undefined;
  let pendingDeck: DisplayDeck | undefined;
  let pendingReset = false;
  let writing = false;
  let channel = 0;

  const flush = () => {
    if (!pendingReset && pendingDeck === undefined) return;
    const sentOn = channel;
    const isReset = pendingReset;
    const targetDeck = pendingDeck;
    pendingReset = false;
    pendingDeck = undefined;
    writing = true;

    const payload: DisplayDeckUpdate = isReset
      ? { reset: true, expectedRevision: stored?.revision }
      : targetDeck!.customized
        ? {
            expectedRevision: stored?.revision,
            views: targetDeck!.views,
            activeView: targetDeck!.activeView,
            defaultTheme: targetDeck!.defaultTheme,
            themes: targetDeck!.themes,
            viewOpts: targetDeck!.viewOpts,
            options: targetDeck!.options,
          }
        : {
            expectedRevision: stored?.revision,
            activeView: targetDeck!.activeView,
          };

    void io.send(payload).then(async res => {
      if (sentOn !== channel) return;
      if (res.ok) {
        const normalized = normalizeDisplayDeck(res.deck);
        stored = normalized;
        writing = false;
        if (pendingReset || pendingDeck !== undefined) {
          flush();
          return;
        }
        io.show(normalized);
        io.succeeded(isReset ? "Restored default dashboard deck" : undefined);
        return;
      }

      if (res.conflict) {
        pendingDeck = undefined;
        pendingReset = false;
        const fresh = await io.reload();
        if (sentOn !== channel) return;
        pendingDeck = undefined;
        pendingReset = false;
        writing = false;
        if (fresh) {
          const normalized = normalizeDisplayDeck(fresh);
          stored = normalized;
          io.show(normalized);
        } else if (stored !== undefined) {
          io.show(stored);
        }
        io.failed("Deck was edited on the Mini screen; reloaded latest layout");
        return;
      }

      writing = false;
      io.failed(res.error);
      if (pendingReset || pendingDeck !== undefined) {
        flush();
        return;
      }
      if (stored !== undefined) {
        io.show(stored);
      }
    });
  };

  return {
    read: raw => {
      const normalized = normalizeDisplayDeck(raw);
      stored = normalized;
      if (!writing && !pendingReset && pendingDeck === undefined) {
        io.show(normalized);
      }
    },
    writeDeck: next => {
      const normalized = normalizeDisplayDeck(next);
      pendingReset = false;
      pendingDeck = normalized;
      io.show(normalized);
      if (!writing) flush();
    },
    resetDefaults: () => {
      pendingDeck = undefined;
      pendingReset = true;
      if (!writing) flush();
    },
    resetChannel: () => {
      channel++;
      writing = false;
      pendingDeck = undefined;
      pendingReset = false;
    },
  };
}
