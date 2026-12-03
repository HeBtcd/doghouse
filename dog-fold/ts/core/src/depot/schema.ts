export interface Problem {
  readonly path: string;
  readonly expected: string;
}

export class InvalidData extends Error {
  readonly problems: readonly Problem[];

  constructor(source: string, problems: readonly Problem[]) {
    super(`${source}: ${problems.map(({ path, expected }) => `${path} should be ${expected}`).join('; ')}`);
    this.problems = problems;
  }
}
