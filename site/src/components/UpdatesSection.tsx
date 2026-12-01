/*
 * File: site/src/components/UpdatesSection.tsx
 * Purpose: The "Latest" section: recent changes from the changelog
 * Author: Akilesh
 * Date: 2026-12-01
 */

import { TOOLKIT_SCREENSHOTS, UPDATES } from "../content/updates";
import { ScreenshotRow } from "./ScreenshotRow";
import { Section } from "./Section";

export function UpdatesSection() {
  return (
    <Section
      id="latest"
      eyebrow="Latest"
      title="What changed most recently."
      intro="Taken from the changelog. Version 0.7.23 is current: of Ubuntu's 488 dynamically linked /usr/bin programs, 421 (86%) translate and 361 (74%) match Linux. The latest application sweep matches Linux on 154 of 171 invocations."
    >
      <ol className="updates" aria-label="Recent changes">
        {UPDATES.map((update) => (
          <li key={update.version} className="detail">
            <p className="eyebrow">{update.version}</p>
            <h3>{update.title}</h3>
            <p>{update.summary}</p>
          </li>
        ))}
      </ol>
      <ScreenshotRow shots={TOOLKIT_SCREENSHOTS} />
    </Section>
  );
}
