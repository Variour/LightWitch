// The hub as the bridge (docs/usb-link.md, "`hub` (hub as bridge)"): the
// catalog questions a round asks go to the hub's session log on its SD card
// and count as played in the group picked at the hub.
import { bad } from './errors.js';
import { need, request } from './fleet.js';

const LINE_MAX = 512; // bytes of the whole line
const ID_ROOM = 16; // `,"id":` with the link's id
// What the hub keeps of each text, in bytes.
const KEEP = { question: 203, answer: 83, category: 31, solution: 127 };

const encoder = new TextEncoder();
const bytes = (s) => encoder.encode(s).length;
const isText = (s) => typeof s === 'string' && s.trim() !== '';

// A text cut to at most n bytes of UTF-8, never inside a character.
function cut(s, n) {
  if (bytes(s) <= n) return s;
  let out = '';
  let size = 0;
  for (const ch of s) {
    const b = bytes(ch);
    if (size + b > n) break;
    out += ch;
    size += b;
  }
  return out;
}

// The whole line within 512 bytes: without the solution, then the longest
// of question and answers shorter.
function fit(line) {
  const size = () => bytes(JSON.stringify(line)) + ID_ROOM;
  if (size() > LINE_MAX) delete line.solution;
  while (size() > LINE_MAX) {
    let longest = -1; // -1 the question, else the answer's index
    for (let i = 0; i < (line.answers ?? []).length; i++) if (bytes(line.answers[i]) > bytes(longest < 0 ? line.question : line.answers[longest])) longest = i;
    if (longest < 0) line.question = cut(line.question, bytes(line.question) - 8);
    else line.answers[longest] = cut(line.answers[longest], bytes(line.answers[longest]) - 8);
  }
}

// One catalog question of a round for the hub's log; without answers for a
// question without them (an estimate on a scale). Reply: whether the group
// picked at the hub (or one above or below it) played it already.
export async function hubQuestion(core, { round, qid, question, answers, correct, category, solution } = {}) {
  if (!Number.isInteger(round) || round < 1) throw bad('round must be the id of a round');
  if (typeof qid !== 'string' || bytes(qid) < 1 || bytes(qid) > 47) throw bad('qid must be 1-47 bytes');
  if (!isText(question)) throw bad('question must be a text');
  const withAnswers = answers !== undefined && answers !== null;
  if (withAnswers && (!Array.isArray(answers) || answers.length < 2 || answers.length > 4 || !answers.every(isText))) throw bad('answers must list 2-4 texts');
  if (correct !== undefined && (!withAnswers || !Number.isInteger(correct) || correct < 1 || correct > answers.length)) throw bad('correct must be 1 to the number of answers, with answers');
  if (category !== undefined && typeof category !== 'string') throw bad('category must be a text');
  if (solution !== undefined && typeof solution !== 'string') throw bad('solution must be a text');
  need(core, 'hub');
  const line = { ns: 'hub', cmd: 'question', round, qid, question: cut(question, KEEP.question) };
  if (withAnswers) line.answers = answers.map((a) => cut(a, KEEP.answer));
  if (correct !== undefined) line.correct = correct;
  if (isText(category)) line.category = cut(category, KEEP.category);
  if (isText(solution)) line.solution = cut(solution, KEEP.solution);
  fit(line);
  const ev = await request(core, line);
  return { round, known: ev.known === true };
}

// What a round is for the hub's screen: poll true for an Abstimmung (a
// choice without a right answer); once it closes, the hub shows one result
// bar per answer. Reply: the round and poll as the hub took them.
export async function hubRound(core, { round, poll } = {}) {
  if (!Number.isInteger(round) || round < 1 || round > 65535) throw bad('round must be the id of a round');
  if (typeof poll !== 'boolean') throw bad('poll must be true or false');
  need(core, 'poll');
  const ev = await request(core, { ns: 'hub', cmd: 'round', round, poll });
  return { round, poll: ev.poll === true };
}
