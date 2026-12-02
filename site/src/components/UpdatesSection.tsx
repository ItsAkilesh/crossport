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
      intro="Taken from the changelog. Version 0.7.27 is current: of Ubuntu's 488 dynamically linked /usr/bin programs, 439 (90%) translate and 372 (76%) match Linux. The latest application sweep matches Linux on 163 of 169 selected invocations. Both sets were used to find and fix defects, so they show development progress. On 244 programs chosen by a rule fixed in advance, 81% translate and 53% match Linux byte for byte (66% after normalizing the program's path)."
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
