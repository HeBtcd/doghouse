export function clipPosition(length: number, seconds: number, loop: boolean): number {
  if (length <= 0) return 0;
  return loop ? ((seconds % length) + length) % length : Math.min(Math.max(seconds, 0), length);
}
