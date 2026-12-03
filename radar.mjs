// Unreal coordinates are in centimeters. Yaw is in degrees.
export function radarContacts(player, targets, rangeMetres = 10) {
  const rangeCm = Math.max(10, Math.min(25, rangeMetres)) * 100;
  const yaw = player.yaw * Math.PI / 180;
  const cos = Math.cos(yaw);
  const sin = Math.sin(yaw);
  const contacts = [];

  for (const target of targets) {
    if (!target.alive || !['hostile', 'friendly'].includes(target.attitude)) {
      continue;
    }

    const dx = target.x - player.x;
    const dy = target.y - player.y;
    const distance = Math.hypot(dx, dy);
    if (distance > rangeCm) {
      continue;
    }

    contacts.push({
      id: target.id,
      right: (-dx * sin + dy * cos) / rangeCm,
      forward: (dx * cos + dy * sin) / rangeCm,
      distanceMeters: distance / 100,
      color: target.attitude === 'hostile' ? 'red' : 'green',
    });
  }

  return contacts;
}
