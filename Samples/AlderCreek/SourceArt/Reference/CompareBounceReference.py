"""Compare antengine's linear GI debug readback with the Cycles EXR region."""

import argparse
import json
import math
from pathlib import Path


def ppm_roi(path, size, center, radius):
    with path.open('rb') as input_file:
        if input_file.readline().strip() != b'P6':
            raise ValueError(f'{path} is not a P6 image')
        width, height = map(int, input_file.readline().split())
        if [width, height] != size or input_file.readline().strip() != b'255':
            raise ValueError(f'{path} has unexpected dimensions or quantization')
        raw = input_file.read()
    if len(raw) != width * height * 3:
        raise ValueError(f'{path} does not contain all RGB pixels')
    cx, cy = center
    result = []
    for y in range(cy - radius, cy + radius + 1):
        for x in range(cx - radius, cx + radius + 1):
            offset = (y * width + x) * 3
            result.append([channel / 255 for channel in raw[offset:offset + 3]])
    return result


def compare(reference, native):
    cases = {}
    for name, variant in reference['variants'].items():
        samples = ppm_roi(native / f'{name}.ppm', reference['resolution'],
                          variant['pixel_center_top_left'], variant['radius_pixels'])
        mean = [sum(channel) / len(samples) for channel in zip(*samples)]
        expected = variant['mean_linear_rgb']
        errors = [actual - target for sample, ref in zip(samples, variant['samples_linear_rgb'])
                  for actual, target in zip(sample, ref)]
        cases[name] = {
            'native_mean_linear_rgb': mean,
            'cycles_mean_linear_rgb': expected,
            'mean_absolute_error_rgb': [abs(a - b) for a, b in zip(mean, expected)],
            'pixel_rmse_rgb': math.sqrt(sum(error ** 2 for error in errors) / len(errors)),
        }

    def channel(name, index, source):
        return cases[name][f'{source}_mean_linear_rgb'][index]

    red, green = 'gi-offscreen-red', 'gi-offscreen-green'
    away, moved = 'gi-blocker-away', 'gi-blocker-moved'
    results = {}
    for source in ['cycles', 'native']:
        clear_green = channel(away, 1, source)
        results[source] = {
            'red_dominates_red_case': channel(red, 0, source) > max(channel(red, 1, source), channel(red, 2, source)),
            'green_dominates_green_case': channel(green, 1, source) > max(channel(green, 0, source), channel(green, 2, source)),
            'turned_off_energy': max(cases['gi-light-off'][f'{source}_mean_linear_rgb']),
            'blocked_green_ratio': channel(moved, 1, source) / clear_green if clear_green > 0 else None,
        }
    errors = {}
    for name, index in [(red, 0), (green, 1), (away, 1)]:
        expected = channel(name, index, 'cycles')
        errors[name] = abs(channel(name, index, 'native') - expected) / expected if expected > 0 else None
    return {
        'cycles_version': reference['version'], 'cycles_samples': reference['samples_per_pixel'],
        'native_encoding': '8-bit linear GI diagnostic, range [0, 1]', 'cases': cases,
        'energy_direction': results, 'dominant_channel_relative_errors': errors,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cycles', type=Path, required=True)
    parser.add_argument('--native', type=Path, required=True)
    parser.add_argument('--report', type=Path, required=True)
    parser.add_argument('--max-relative-error', type=float, default=.5)
    args = parser.parse_args()
    result = compare(json.loads(args.cycles.read_text(encoding='utf-8')), args.native)
    gates = {
        source: data['red_dominates_red_case'] and data['green_dominates_green_case'] and
                data['turned_off_energy'] <= 1 / 255 and data['blocked_green_ratio'] is not None and
                data['blocked_green_ratio'] < .25
        for source, data in result['energy_direction'].items()
    }
    gates['dominant_channel_energy'] = all(
        error is not None and error <= args.max_relative_error
        for error in result['dominant_channel_relative_errors'].values())
    result['gates'] = gates
    result['max_relative_error'] = args.max_relative_error
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(result, indent=2) + '\n', encoding='utf-8')
    return 0 if all(gates.values()) else 1


if __name__ == '__main__':
    raise SystemExit(main())
