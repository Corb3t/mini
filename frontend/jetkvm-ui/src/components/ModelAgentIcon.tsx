import { useId } from "react";
import { SiClaude, SiOpenai } from "react-icons/si";

export type BrandKind = "claude" | "gemini" | "openai" | "antigravity" | "mcp";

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
  if (
    s.includes("gpt") ||
    s.includes("openai") ||
    s.includes("codex") ||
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
  return null;
}

export function resolveBrandKind(model?: string, agent?: string): BrandKind {
  return matchBrand(model) ?? matchBrand(agent) ?? "mcp";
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
  const gradId = useId();
  const brand = resolveBrandKind(model, agent);

  if (brand === "claude") {
    return (
      <SiClaude
        className={className}
        style={monochrome ? undefined : { color: "#D97757" }}
        aria-hidden="true"
      />
    );
  }

  if (brand === "openai") {
    return (
      <SiOpenai
        className={className}
        style={monochrome ? undefined : { color: "#10A37F" }}
        aria-hidden="true"
      />
    );
  }

  if (brand === "gemini") {
    return (
      <svg viewBox="0 0 24 24" className={className} aria-hidden="true">
        {!monochrome && (
          <defs>
            <linearGradient id={gradId} x1="0%" y1="0%" x2="100%" y2="100%">
              <stop offset="0%" stopColor="#38BDF8" />
              <stop offset="50%" stopColor="#818CF8" />
              <stop offset="100%" stopColor="#C084FC" />
            </linearGradient>
          </defs>
        )}
        <path
          d="M12 2C12 7.52 7.52 12 2 12C7.52 12 12 16.48 12 22C12 16.48 16.48 12 22 12C16.48 12 12 7.52 12 2Z"
          fill={monochrome ? "currentColor" : `url(#${gradId})`}
        />
      </svg>
    );
  }

  if (brand === "antigravity") {
    return (
      <svg viewBox="0 0 24 24" className={className} aria-hidden="true">
        {!monochrome && (
          <defs>
            <linearGradient id={gradId} x1="0%" y1="0%" x2="0%" y2="100%">
              <stop offset="0%" stopColor="#38BDF8" />
              <stop offset="100%" stopColor="#6366F1" />
            </linearGradient>
          </defs>
        )}
        <path
          d="M12 3L4 20h3.1l1.8-4h6.2l1.8 4H20L12 3zm-1.8 10L12 8.9 13.8 13h-3.6z"
          fill={monochrome ? "currentColor" : `url(#${gradId})`}
        />
      </svg>
    );
  }

  return (
    <svg
      viewBox="0 0 24 24"
      fill="none"
      stroke={monochrome ? "currentColor" : "#A855F7"}
      strokeWidth={2}
      strokeLinecap="round"
      strokeLinejoin="round"
      className={className}
      aria-hidden="true"
    >
      <path d="M3.5 14.5 10.6 7.4a3.5 3.5 0 0 1 5 5l-5 5" />
      <path d="m10.6 17.4 5-5a3.5 3.5 0 0 1 5 5l-5.6 5.6" />
      <path d="m7.1 10.9 5-5a3.5 3.5 0 0 1 5 5l-5 5" />
    </svg>
  );
}
