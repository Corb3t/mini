import { useId } from "react";

export type BrandKind =
  | "claude"
  | "gemini"
  | "openai"
  | "codex"
  | "antigravity"
  | "cursor"
  | "local"
  | "mcp";

export type ViewerSourceKind = "tailscale" | "cloud" | "hotspot" | "lan";

function matchBrand(text: string | undefined): BrandKind | null {
  if (!text) return null;
  const s = text.toLowerCase();
  if (
    s.includes("claude") ||
    s.includes("opus") ||
    s.includes("sonnet") ||
    s.includes("haiku") ||
    s.includes("anthropic")
  ) {
    return "claude";
  }
  if (s.includes("gemini") || s.includes("gemma")) {
    return "gemini";
  }
  if (s.includes("codex")) {
    return "codex";
  }
  if (
    s.includes("gpt") ||
    s.includes("openai") ||
    s.includes("chatgpt") ||
    /\bo[134]\b/.test(s) ||
    s.includes("o1-") ||
    s.includes("o3-") ||
    s.includes("o4-")
  ) {
    return "openai";
  }
  if (s.includes("antigravity") || s.includes("agy")) {
    return "antigravity";
  }
  if (
    s.includes("cursor") ||
    s.includes("windsurf") ||
    s.includes("cline") ||
    s.includes("roo") ||
    s.includes("aider") ||
    s.includes("copilot")
  ) {
    return "cursor";
  }
  if (
    s.includes("llama") ||
    s.includes("ollama") ||
    s.includes("deepseek") ||
    s.includes("qwen") ||
    s.includes("mistral") ||
    s.includes("grok") ||
    s.includes("local") ||
    s.includes("lmstudio")
  ) {
    return "local";
  }
  return null;
}

export function resolveBrandKind(model?: string, agent?: string): BrandKind {
  return matchBrand(model) ?? matchBrand(agent) ?? "mcp";
}

export function resolveViewerSourceKind(source?: string): ViewerSourceKind {
  const s = (source ?? "").toLowerCase();
  if (s === "tailscale") return "tailscale";
  if (s === "cloud") return "cloud";
  if (s === "hotspot") return "hotspot";
  return "lan";
}

interface ModelAgentIconProps {
  readonly model?: string;
  readonly agent?: string;
  readonly className?: string;
  readonly monochrome?: boolean;
}

export function ModelAgentIcon({
  model,
  agent,
  className = "h-3.5 w-3.5 shrink-0",
  monochrome = false,
}: ModelAgentIconProps) {
  const uid = useId();
  const bgId = `${uid}-bg`;
  const fgId = `${uid}-fg`;
  const brand = resolveBrandKind(model, agent);

  if (brand === "claude") {
    return (
      <svg viewBox="0 0 24 24" className={className} aria-hidden="true">
        {!monochrome && (
          <defs>
            <linearGradient id={bgId} x1="0%" y1="0%" x2="100%" y2="100%">
              <stop offset="0%" stopColor="#5C2616" />
              <stop offset="100%" stopColor="#2B1109" />
            </linearGradient>
            <radialGradient id={fgId} cx="50%" cy="50%" r="50%">
              <stop offset="0%" stopColor="#FEF3C7" />
              <stop offset="50%" stopColor="#FDBA74" />
              <stop offset="100%" stopColor="#E07A5F" />
            </radialGradient>
          </defs>
        )}
        {!monochrome && (
          <rect
            x="1.25"
            y="1.25"
            width="21.5"
            height="21.5"
            rx="6"
            fill={`url(#${bgId})`}
            stroke="#FB923C"
            strokeWidth="1.2"
          />
        )}
        <g
          stroke={monochrome ? "currentColor" : `url(#${fgId})`}
          strokeWidth="1.9"
          strokeLinecap="round"
        >
          <line x1="12" y1="5.2" x2="12" y2="18.8" />
          <line x1="5.2" y1="12" x2="18.8" y2="12" />
          <line x1="7.2" y1="7.2" x2="16.8" y2="16.8" />
          <line x1="16.8" y1="7.2" x2="7.2" y2="16.8" />
          <line x1="9.4" y1="5.7" x2="14.6" y2="18.3" />
          <line x1="18.3" y1="9.4" x2="5.7" y2="14.6" />
        </g>
        <circle cx="12" cy="12" r="2.2" fill={monochrome ? "currentColor" : "#FEF3C7"} />
      </svg>
    );
  }

  if (brand === "gemini") {
    return (
      <svg viewBox="0 0 24 24" className={className} aria-hidden="true">
        {!monochrome && (
          <defs>
            <linearGradient id={bgId} x1="0%" y1="0%" x2="100%" y2="100%">
              <stop offset="0%" stopColor="#1B214A" />
              <stop offset="100%" stopColor="#2C184F" />
            </linearGradient>
            <linearGradient id={fgId} x1="0%" y1="0%" x2="100%" y2="100%">
              <stop offset="0%" stopColor="#67E8F9" />
              <stop offset="35%" stopColor="#38BDF8" />
              <stop offset="70%" stopColor="#A855F7" />
              <stop offset="100%" stopColor="#F472B6" />
            </linearGradient>
          </defs>
        )}
        {!monochrome && (
          <rect
            x="1.25"
            y="1.25"
            width="21.5"
            height="21.5"
            rx="6"
            fill={`url(#${bgId})`}
            stroke="#818CF8"
            strokeWidth="1.2"
          />
        )}
        <path
          d="M12 4.6C12 8.7 8.7 12 4.6 12C8.7 12 12 15.3 12 19.4C12 15.3 15.3 12 19.4 12C15.3 12 12 8.7 12 4.6Z"
          fill={monochrome ? "currentColor" : `url(#${fgId})`}
        />
        {!monochrome && <circle cx="12" cy="12" r="1.5" fill="#FFFFFF" opacity="0.85" />}
      </svg>
    );
  }

  if (brand === "openai") {
    return (
      <svg viewBox="0 0 24 24" className={className} aria-hidden="true">
        {!monochrome && (
          <defs>
            <linearGradient id={bgId} x1="0%" y1="0%" x2="100%" y2="100%">
              <stop offset="0%" stopColor="#083D31" />
              <stop offset="100%" stopColor="#05221B" />
            </linearGradient>
            <linearGradient id={fgId} x1="0%" y1="0%" x2="100%" y2="100%">
              <stop offset="0%" stopColor="#D1FAE5" />
              <stop offset="50%" stopColor="#34D399" />
              <stop offset="100%" stopColor="#10A37F" />
            </linearGradient>
          </defs>
        )}
        {!monochrome && (
          <rect
            x="1.25"
            y="1.25"
            width="21.5"
            height="21.5"
            rx="6"
            fill={`url(#${bgId})`}
            stroke="#34D399"
            strokeWidth="1.2"
          />
        )}
        <g
          fill="none"
          stroke={monochrome ? "currentColor" : `url(#${fgId})`}
          strokeWidth="1.65"
        >
          <circle cx="12" cy="8.7" r="3.2" />
          <circle cx="14.9" cy="10.3" r="3.2" />
          <circle cx="14.9" cy="13.7" r="3.2" />
          <circle cx="12" cy="15.3" r="3.2" />
          <circle cx="9.1" cy="13.7" r="3.2" />
          <circle cx="9.1" cy="10.3" r="3.2" />
        </g>
        {!monochrome && <circle cx="12" cy="12" r="1.7" fill="#062C23" />}
      </svg>
    );
  }

  if (brand === "codex") {
    return (
      <svg viewBox="0 0 24 24" className={className} aria-hidden="true">
        {!monochrome && (
          <defs>
            <linearGradient id={bgId} x1="0%" y1="0%" x2="100%" y2="100%">
              <stop offset="0%" stopColor="#133166" />
              <stop offset="100%" stopColor="#091836" />
            </linearGradient>
            <linearGradient id={fgId} x1="0%" y1="0%" x2="100%" y2="100%">
              <stop offset="0%" stopColor="#CFFAFE" />
              <stop offset="55%" stopColor="#38BDF8" />
              <stop offset="100%" stopColor="#60A5FA" />
            </linearGradient>
          </defs>
        )}
        {!monochrome && (
          <rect
            x="1.25"
            y="1.25"
            width="21.5"
            height="21.5"
            rx="6"
            fill={`url(#${bgId})`}
            stroke="#38BDF8"
            strokeWidth="1.2"
          />
        )}
        <path
          d="M6.8 8.2L11.4 12L6.8 15.8"
          fill="none"
          stroke={monochrome ? "currentColor" : `url(#${fgId})`}
          strokeWidth="2.2"
          strokeLinecap="round"
          strokeLinejoin="round"
        />
        <line
          x1="12.8"
          y1="15.8"
          x2="17.8"
          y2="15.8"
          stroke={monochrome ? "currentColor" : `url(#${fgId})`}
          strokeWidth="2.2"
          strokeLinecap="round"
        />
      </svg>
    );
  }

  if (brand === "antigravity") {
    return (
      <svg viewBox="0 0 24 24" className={className} aria-hidden="true">
        {!monochrome && (
          <defs>
            <linearGradient id={bgId} x1="0%" y1="0%" x2="100%" y2="100%">
              <stop offset="0%" stopColor="#1B1E54" />
              <stop offset="100%" stopColor="#2B1659" />
            </linearGradient>
            <linearGradient id={fgId} x1="0%" y1="0%" x2="0%" y2="100%">
              <stop offset="0%" stopColor="#A5F3FC" />
              <stop offset="45%" stopColor="#38BDF8" />
              <stop offset="80%" stopColor="#818CF8" />
              <stop offset="100%" stopColor="#C084FC" />
            </linearGradient>
          </defs>
        )}
        {!monochrome && (
          <rect
            x="1.25"
            y="1.25"
            width="21.5"
            height="21.5"
            rx="6"
            fill={`url(#${bgId})`}
            stroke="#60A5FA"
            strokeWidth="1.2"
          />
        )}
        <path
          d="M12 5.2L6.2 18.4h2.6l1.3-3.1h3.8l1.3 3.1h2.6L12 5.2zm-1.1 7.9L12 10.2l1.1 2.9h-2.2z"
          fill={monochrome ? "currentColor" : `url(#${fgId})`}
        />
        {!monochrome && <circle cx="12" cy="11.2" r="1.2" fill="#E0F2FE" />}
      </svg>
    );
  }

  if (brand === "cursor") {
    return (
      <svg viewBox="0 0 24 24" className={className} aria-hidden="true">
        {!monochrome && (
          <defs>
            <linearGradient id={bgId} x1="0%" y1="0%" x2="100%" y2="100%">
              <stop offset="0%" stopColor="#1A2540" />
              <stop offset="100%" stopColor="#0F172A" />
            </linearGradient>
          </defs>
        )}
        {!monochrome && (
          <rect
            x="1.25"
            y="1.25"
            width="21.5"
            height="21.5"
            rx="6"
            fill={`url(#${bgId})`}
            stroke="#22D3EE"
            strokeWidth="1.2"
          />
        )}
        <polygon
          points="12,4.6 5.8,8.4 12,12 18.2,8.4"
          fill={monochrome ? "currentColor" : "#67E8F9"}
        />
        <polygon
          points="5.8,8.4 12,12 12,19.4 5.8,15.6"
          fill={monochrome ? "currentColor" : "#818CF8"}
          opacity={monochrome ? 0.7 : 1}
        />
        <polygon
          points="18.2,8.4 12,12 12,19.4 18.2,15.6"
          fill={monochrome ? "currentColor" : "#C084FC"}
          opacity={monochrome ? 0.45 : 1}
        />
      </svg>
    );
  }

  if (brand === "local") {
    return (
      <svg viewBox="0 0 24 24" className={className} aria-hidden="true">
        {!monochrome && (
          <defs>
            <linearGradient id={bgId} x1="0%" y1="0%" x2="100%" y2="100%">
              <stop offset="0%" stopColor="#4A2206" />
              <stop offset="100%" stopColor="#291103" />
            </linearGradient>
            <linearGradient id={fgId} x1="0%" y1="0%" x2="0%" y2="100%">
              <stop offset="0%" stopColor="#FDE047" />
              <stop offset="50%" stopColor="#F59E0B" />
              <stop offset="100%" stopColor="#EA580C" />
            </linearGradient>
          </defs>
        )}
        {!monochrome && (
          <rect
            x="1.25"
            y="1.25"
            width="21.5"
            height="21.5"
            rx="6"
            fill={`url(#${bgId})`}
            stroke="#FBBF24"
            strokeWidth="1.2"
          />
        )}
        <path
          d="M12.3 4.8C12.3 4.8 17.6 8.8 17.6 13.6C17.6 16.8 15.1 19.2 12 19.2C8.9 19.2 6.4 16.8 6.4 13.6C6.4 10.6 8.6 8.2 10.1 6.9C10.1 8.5 11.1 9.5 11.1 9.5C11.1 7.6 12.3 4.8 12.3 4.8Z"
          fill={monochrome ? "currentColor" : `url(#${fgId})`}
        />
        {!monochrome && <circle cx="12" cy="14.6" r="2.1" fill="#FEF9C3" />}
      </svg>
    );
  }

  return (
    <svg viewBox="0 0 24 24" className={className} aria-hidden="true">
      {!monochrome && (
        <defs>
          <linearGradient id={bgId} x1="0%" y1="0%" x2="100%" y2="100%">
            <stop offset="0%" stopColor="#3D1266" />
            <stop offset="100%" stopColor="#200938" />
          </linearGradient>
          <linearGradient id={fgId} x1="0%" y1="0%" x2="100%" y2="100%">
            <stop offset="0%" stopColor="#FAE8FF" />
            <stop offset="50%" stopColor="#E879F9" />
            <stop offset="100%" stopColor="#A855F7" />
          </linearGradient>
        </defs>
      )}
      {!monochrome && (
        <rect
          x="1.25"
          y="1.25"
          width="21.5"
          height="21.5"
          rx="6"
          fill={`url(#${bgId})`}
          stroke="#E879F9"
          strokeWidth="1.2"
        />
      )}
      <g
        fill="none"
        stroke={monochrome ? "currentColor" : `url(#${fgId})`}
        strokeWidth="1.9"
        strokeLinecap="round"
        strokeLinejoin="round"
      >
        <circle cx="8.4" cy="8.4" r="2.6" />
        <circle cx="15.6" cy="15.6" r="2.6" />
        <line x1="7.2" y1="16.4" x2="13.6" y2="10" />
        <line x1="10.4" y1="14" x2="16.8" y2="7.6" />
      </g>
    </svg>
  );
}

interface ViewerSourceIconProps {
  readonly source?: string;
  readonly className?: string;
}

export function ViewerSourceIcon({
  source,
  className = "h-3.5 w-3.5 shrink-0",
}: ViewerSourceIconProps) {
  const uid = useId();
  const bgId = `${uid}-vbg`;
  const fgId = `${uid}-vfg`;
  const kind = resolveViewerSourceKind(source);

  if (kind === "tailscale") {
    const coords = [7.2, 12, 16.8];
    const active = new Set(["0,1", "1,1", "2,1", "1,2"]);
    return (
      <svg viewBox="0 0 24 24" className={className} aria-hidden="true">
        <defs>
          <linearGradient id={bgId} x1="0%" y1="0%" x2="100%" y2="100%">
            <stop offset="0%" stopColor="#1B2845" />
            <stop offset="100%" stopColor="#0E172A" />
          </linearGradient>
          <linearGradient id={fgId} x1="0%" y1="0%" x2="0%" y2="100%">
            <stop offset="0%" stopColor="#F0F9FF" />
            <stop offset="100%" stopColor="#38BDF8" />
          </linearGradient>
        </defs>
        <rect
          x="1.25"
          y="1.25"
          width="21.5"
          height="21.5"
          rx="6"
          fill={`url(#${bgId})`}
          stroke="#60A5FA"
          strokeWidth="1.2"
        />
        {coords.map((cy, gy) =>
          coords.map((cx, gx) => (
            <circle
              key={`${gx}-${gy}`}
              cx={cx}
              cy={cy}
              r={1.65}
              fill={active.has(`${gx},${gy}`) ? `url(#${fgId})` : "#64748B"}
              opacity={active.has(`${gx},${gy}`) ? 1 : 0.75}
            />
          )),
        )}
      </svg>
    );
  }

  if (kind === "cloud") {
    return (
      <svg viewBox="0 0 24 24" className={className} aria-hidden="true">
        <defs>
          <linearGradient id={bgId} x1="0%" y1="0%" x2="100%" y2="100%">
            <stop offset="0%" stopColor="#0D3B73" />
            <stop offset="100%" stopColor="#072142" />
          </linearGradient>
          <linearGradient id={fgId} x1="0%" y1="0%" x2="0%" y2="100%">
            <stop offset="0%" stopColor="#F0F9FF" />
            <stop offset="55%" stopColor="#7DD3FC" />
            <stop offset="100%" stopColor="#38BDF8" />
          </linearGradient>
        </defs>
        <rect
          x="1.25"
          y="1.25"
          width="21.5"
          height="21.5"
          rx="6"
          fill={`url(#${bgId})`}
          stroke="#38BDF8"
          strokeWidth="1.2"
        />
        <path
          d="M8 16.5h8.2a3.1 3.1 0 0 0 .4-6.17 4.4 4.4 0 0 0-8.46-1.08A2.9 2.9 0 0 0 8 16.5Z"
          fill={`url(#${fgId})`}
        />
      </svg>
    );
  }

  if (kind === "hotspot") {
    return (
      <svg viewBox="0 0 24 24" className={className} aria-hidden="true">
        <defs>
          <linearGradient id={bgId} x1="0%" y1="0%" x2="100%" y2="100%">
            <stop offset="0%" stopColor="#4F2308" />
            <stop offset="100%" stopColor="#2B1204" />
          </linearGradient>
          <linearGradient id={fgId} x1="0%" y1="0%" x2="0%" y2="100%">
            <stop offset="0%" stopColor="#FEF08A" />
            <stop offset="55%" stopColor="#FB923C" />
            <stop offset="100%" stopColor="#F97316" />
          </linearGradient>
        </defs>
        <rect
          x="1.25"
          y="1.25"
          width="21.5"
          height="21.5"
          rx="6"
          fill={`url(#${bgId})`}
          stroke="#FB923C"
          strokeWidth="1.2"
        />
        <path
          d="M6.2 10.6a8.2 8.2 0 0 1 11.6 0M8.8 13.4a4.6 4.6 0 0 1 6.4 0"
          fill="none"
          stroke={`url(#${fgId})`}
          strokeWidth="2"
          strokeLinecap="round"
        />
        <circle cx="12" cy="16.8" r="1.7" fill="#FEF08A" />
      </svg>
    );
  }

  return (
    <svg viewBox="0 0 24 24" className={className} aria-hidden="true">
      <defs>
        <linearGradient id={bgId} x1="0%" y1="0%" x2="100%" y2="100%">
          <stop offset="0%" stopColor="#0B4638" />
          <stop offset="100%" stopColor="#05251E" />
        </linearGradient>
        <linearGradient id={fgId} x1="0%" y1="0%" x2="100%" y2="100%">
          <stop offset="0%" stopColor="#CCFBF1" />
          <stop offset="55%" stopColor="#2DD4BF" />
          <stop offset="100%" stopColor="#10B981" />
        </linearGradient>
      </defs>
      <rect
        x="1.25"
        y="1.25"
        width="21.5"
        height="21.5"
        rx="6"
        fill={`url(#${bgId})`}
        stroke="#2DD4BF"
        strokeWidth="1.2"
      />
      <path
        d="M4.8 12C6.4 8.7 9 7.2 12 7.2S17.6 8.7 19.2 12c-1.6 3.3-4.2 4.8-7.2 4.8S6.4 15.3 4.8 12Z"
        fill="none"
        stroke={`url(#${fgId})`}
        strokeWidth="1.9"
      />
      <circle cx="12" cy="12" r="2.7" fill="#CCFBF1" />
      <circle cx="12" cy="12" r="1.15" fill="#064E3B" />
    </svg>
  );
}
