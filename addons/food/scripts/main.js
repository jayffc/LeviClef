import { world, system, GameMode } from "@minecraft/server";

// Vanilla nutrition and saturation gains for the four cooked meats in the planner.
const meals = new Map([
  ["minecraft:cooked_beef", [8, 12.8]], ["minecraft:cooked_porkchop", [8, 12.8]],
  ["minecraft:cooked_chicken", [6, 7.2]], ["minecraft:cooked_mutton", [6, 9.6]]
]);

function feed(player) {
  if (player.getGameMode() !== GameMode.Survival) return;
  const hunger = player.getComponent("minecraft:player.hunger");
  const health = player.getComponent("minecraft:health");
  const saturation = player.getComponent("minecraft:player.saturation");
  if (!hunger || !health || !saturation) return;
  const before = hunger.currentValue;
  const missing = hunger.effectiveMax - before;
  if (!(missing > 0) || health.currentValue <= 0) return;
  const injured = health.currentValue <= health.effectiveMax / 2;
  if (missing < 6 && !injured) return;
  const bag = player.getComponent("minecraft:inventory")?.container;
  if (!bag) return;
  let best;
  for (let slot = 0; slot < bag.size; ++slot) {
    const item = bag.getItem(slot);
    const meal = meals.get(item?.typeId);
    if (!meal) continue;
    const [nutrition, gain] = meal;
    if (!injured && before > 12 && nutrition > missing) continue;
    const score = Math.min(nutrition, missing) * 100 - Math.max(0, nutrition - missing) * 20 + gain;
    if (!best || score > best.score) best = { slot, item, nutrition, gain, score };
  }
  if (!best) return;
  const priorSaturation = saturation.currentValue;
  const after = Math.min(hunger.effectiveMax, before + best.nutrition);
  const remainder = best.item.clone();
  if (remainder.amount > 1) remainder.amount--;
  bag.setItem(best.slot, best.item.amount === 1 ? undefined : remainder);
  try {
    if (!hunger.setCurrentValue(after)) throw Error("Hunger update rejected");
    if (!saturation.setCurrentValue(Math.min(after, saturation.effectiveMax, priorSaturation + best.gain)))
      throw Error("Saturation update rejected");
  } catch (error) {
    hunger.setCurrentValue(before);
    saturation.setCurrentValue(priorSaturation);
    bag.setItem(best.slot, best.item);
    throw error;
  }
}

system.runInterval(() => {
  const players = world.getAllPlayers();
  if (players.length === 1) feed(players[0]);
}, 40);
