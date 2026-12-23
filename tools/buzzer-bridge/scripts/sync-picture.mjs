// Copies the picture of the buzzer into web/, where the playground also finds
// it in the packed bridge and on the website.
import fs from 'node:fs';

const FROM = new URL('../../buzzer-picture/buzzer-picture.js', import.meta.url);
const TO = new URL('../web/buzzer-picture.js', import.meta.url);

export const copyOf = (text) => `// SOURCE: tools/buzzer-picture/buzzer-picture.js, copied by \`npm run picture\`; edit it there.\n${text}`;

if (process.argv[1] && import.meta.url === new URL(`file://${process.argv[1]}`).href) {
  fs.writeFileSync(TO, copyOf(fs.readFileSync(FROM, 'utf8')));
}
