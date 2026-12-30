"""Configure and compile Apex Relay and its bundled dependencies."""

import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
from build_versions import read_version
from check_assets import check_source


def build(options):
    from build_python import BASE, run_in_environment
    run_in_environment()
    root = Path(__file__).resolve().parents[1]
    engine = options.engine.resolve()
    engine_tools = engine / 'tools'
    if not (engine_tools / 'build_report.py').is_file():
        raise ValueError(f'JSD build tools are missing at {engine_tools}. Apply the engine update before building.')
    sys.path.insert(0, str(engine_tools))
    from build_report import BuildReport

    release = read_version(root / 'VERSION')
    expected_engine = read_version(root / 'ENGINE_VERSION')
    identity=engine/'JSD_PROJECT.json'
    if not identity.is_file():
        raise ValueError(f'Missing engine identity {identity}')
    meta=json.loads(identity.read_text(encoding='utf-8'))
    engine_release=meta.get('version')
    if meta.get('project_id')!='jsd.engine' or engine_release!=expected_engine:
        raise ValueError(f'Apex Relay requires the JSD {expected_engine} source tree. Found {engine_release} at {engine}')
    if options.target == "relay-release" and options.configuration != "Release":
        raise ValueError("The distributable package uses the Release configuration.")
    component = {"relay-world-build": "world", "relay-vehicles-build": "vehicles",
                 "relay-game-assets-build": "game-assets", "relay-car-assets-build": "car-assets"}.get(options.target, "game")
    # VehicleImport.cmake validates every model and reports the whole batch.
    check_source(root, component, defer_models=True)
    env=dict(os.environ,CMAKE=options.cmake,JSD_HEADLESS_ONLY=options.headless)
    helper=engine/'cmake/build-common.sh'
    subprocess.run(['bash','-c','source "$1" && jsd_engine_root="$2" && jsd_require_tools',
                    'relay-build', str(helper),str(engine)],env=env,check=True)

    directory = options.directory.absolute()
    cmake = shutil.which(options.cmake)
    if not cmake:
        raise ValueError('CMake 3.21 or newer is required.')
    config = options.configuration
    configure = [cmake, '-S', str(root), '-B', str(directory), f'-DRACE_ENGINE={engine}',
                 f'-DAPEX_BOOTSTRAP_PYTHON:FILEPATH={BASE}', f'-DJSD_GUARD_PYTHON:FILEPATH={sys.executable}',
                 f'-DJSD_HEADLESS_ONLY={options.headless}', f'-DCMAKE_BUILD_TYPE={config}',
                 f'-DRACE_COMPONENT={component}', f'-DRACE_COPY_LOOSE_ASSETS={"OFF" if options.target=="relay-release" else "ON"}']
    if options.build_tests:
        configure.append('-DBUILD_TESTING=ON')
    tag = f'Apex Relay v{release} / JSD Game Engine v{engine_release}'
    print(f'Parallel build jobs: {options.jobs}', flush=True)
    with BuildReport(cmake, directory, config, tag, env) as report:
        report.run('Configure', configure)
        compile_args = [cmake, '--build', str(directory), '--config', config, '--parallel', options.jobs]
        if not options.build_tests or options.target != 'apex-relay':
            compile_args.extend(['--target', options.target])
            if options.build_tests and component == "game":
                compile_args.extend(['relay-tests', 'relay-audio-tests'])
        report.run('Build', compile_args)
        print(f'Built {options.target} in {directory}', flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('engine', type=Path)
    parser.add_argument('directory', type=Path)
    parser.add_argument('cmake')
    parser.add_argument('configuration', choices=('Release', 'Debug'))
    parser.add_argument('jobs')
    parser.add_argument('headless', choices=('ON', 'OFF'))
    parser.add_argument('--build-tests', action='store_true')
    parser.add_argument('--target', default='apex-relay',
                        choices=('apex-relay','relay-release','relay-world-build','relay-vehicles-build',
                                 'relay-game-assets-build','relay-car-assets-build'))
    try:
        build(parser.parse_args())
    except subprocess.CalledProcessError as error:
        sys.exit(error.returncode)
    except (OSError, RuntimeError, ValueError, KeyError) as error:
        sys.exit(f'Apex Relay: {error}')
