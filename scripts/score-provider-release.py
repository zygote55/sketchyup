#!/usr/bin/env python3
"""Score frozen, repeated provider trials plus explicit receipt/text review.

Inputs stay private. Output contains only whitelisted metrics and hashes.
This does not infer semantic correctness from provider completion text.
Corpus version 1 scoring is unchanged. Version 2 additionally requires the
deterministic undo and recovery postconditions recorded by provider_trial on
every run; any failure is a blocking engine defect, not model variance.
Version 3 keeps the version 2 rules and freezes the native ChatGPT-plan limits
of PR #338; reports must also match a profile's outputTokenLimitEnforced.
Version 4 keeps the version 3 rules and runs through the native assistant session
with its 15-minute task lifetime (R086.e). Every report must also match the frozen
assistant surface: the native session and draft ceiling, each task's command
authorization and tool-list hash, and the profile's instruction hash, which every
recorded provider request must carry.
Version 5 keeps the version 4 rules and freezes the R095.g tool surface, which adds
site.describe, terrain.describe and terrain.elevation_at to every task's tools.
Version 6 keeps the version 5 rules and freezes the R099.c tool surface, which adds
camera_path.describe, render_preset.describe and presentation.describe.
Version 7 keeps the controls and freezes the initial CompactV1 surface. It
requires per-turn and cumulative serialized tool bytes for the grouped surface.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re


def require(condition, message):
    if not condition:
        raise ValueError(message)


def digest(data):
    return hashlib.sha256(data).hexdigest()


POSTCONDITIONS = ('undoRestores', 'recoveryRestores')
POSTCONDITION_BLOCKERS = ('undoNotRestored', 'recoveryNotRestored', 'testFaultInjected')
# Per-turn host budget and binding follow this marker in the provider instructions.
HOST_BUDGET_MARKER = '\nHost task budget: '
COMPACT_TOOL_MODE = 'compact-v1'
COMPACT_DISCOVERY = {'assistant.search_tools', 'assistant.load_tool_groups'}
COMPACT_REVIEW = {'transaction.begin', 'transaction.apply', 'transaction.describe',
                  'transaction.inspect', 'transaction.diff', 'transaction.preview'}
OLLAMA_BOUNDS = {'minimum', 'maximum', 'minLength', 'maxLength', 'pattern', 'minItems',
                 'maxItems', 'additionalProperties'}


def recorded_instructions(exchange):
    """The instructions a recorded provider request carried, or None for other requests."""
    request = exchange.get('request')
    if not isinstance(request, dict):
        return None
    if 'instructions' in request:  # OpenAI Responses
        return request['instructions']
    messages = request.get('messages')
    if isinstance(messages, list) and messages and isinstance(messages[0], dict) and \
            messages[0].get('role') == 'system':  # Ollama chat
        return messages[0].get('content')
    return None


def check_assistant_surface(manifest, data, trial):
    """Version 4: the run used the frozen native session, tools and instructions."""
    assistant = manifest['assistant']
    surface = assistant['surfaces'][trial]
    require(data['assistantSession'] == assistant['session'] and
            data['maximumDraftTtlSeconds'] == assistant['maximumDraftTtlSeconds'],
            'Assistant session drift')
    require(data['clarificationAvailable'] is assistant['clarificationAvailable'] and
            data['allowedCommands'] == surface['allowedCommands'] and
            data['toolsSha256'] == surface['toolsSha256'], 'Assistant tool surface drift')
    instructions = data['instructionsSha256']
    require(isinstance(instructions, str) and len(instructions) == 64,
            'Missing instructions hash')
    compact = manifest['corpusVersion'] == 7
    for exchange in data['exchanges']:
        text = recorded_instructions(exchange)
        if compact and exchange.get('path') in ('/api/chat', '/v1/responses'):
            require(isinstance(text, str), 'Missing recorded generation instructions')
        if text is None:
            continue
        require(isinstance(text, str), 'Recorded instructions are not text')
        static, marker, _ = text.partition(HOST_BUDGET_MARKER)
        require(marker and digest(static.encode()) == instructions,
                'Recorded instructions differ from instructionsSha256')


def unique_object(pairs):
    result = dict(pairs)
    require(len(result) == len(pairs), 'Duplicate keys in compact tool evidence')
    return result


def json_shape_equal(a, b):
    # Python equality treats true as 1. JSON schemas distinguish them.
    return json.dumps(a, sort_keys=True) == json.dumps(b, sort_keys=True)


def check_ollama_schema(host, wire):
    """Check Ollama's retained constraints and the hints added by nativeSchema."""
    if isinstance(host, list):
        require(isinstance(wire, list) and len(host) == len(wire), 'Ollama tool schema drift')
        for original, translated in zip(host, wire):
            check_ollama_schema(original, translated)
    elif isinstance(host, dict):
        require(isinstance(wire, dict), 'Ollama tool schema drift')
        expected = dict(host)
        if 'const' in host:
            constant = host['const']
            types = {str: 'string', bool: 'boolean', int: 'number', float: 'number',
                     type(None): 'null', list: 'array', dict: 'object'}
            expected.setdefault('type', types[type(constant)])
            expected.setdefault('enum', [constant])
        if 'oneOf' in host:
            expected.setdefault('anyOf', host['oneOf'])
        bounds = {key: host[key] for key in host.keys() & OLLAMA_BOUNDS}
        if bounds:
            description = host.get('description', '')
            prefix = (description if isinstance(description, str) else '') + ' Constraints: '
            translated = wire.get('description')
            require(isinstance(translated, str) and translated.startswith(prefix) and
                    json_shape_equal(json.loads(translated[len(prefix):],
                                                object_pairs_hook=unique_object), bounds),
                    'Ollama tool constraint description drift')
            expected['description'] = translated
        require(wire.keys() == expected.keys(), 'Ollama tool schema drift')
        for key, value in expected.items():
            check_ollama_schema(value, wire[key])
    else:
        require(json_shape_equal(host, wire), 'Ollama tool schema drift')


def check_command_grant(schema, allowed):
    if isinstance(schema, list):
        for value in schema:
            check_command_grant(value, allowed)
    elif isinstance(schema, dict):
        properties = schema.get('properties', {})
        if isinstance(properties, dict) and 'command' in properties:
            command = properties['command']
            require(isinstance(command, dict) and isinstance(command.get('const'), str) and
                    command['const'] in allowed, 'Compact tool advertises an ungranted command')
        for value in schema.values():
            check_command_grant(value, allowed)


def load_compact_catalog(serialized, allowed):
    require(isinstance(serialized, str) and
            not any(token.isspace() for token in
                    re.findall(r'"(?:\\.|[^"\\])*"|\s+', serialized)),
            'Missing or noncompact host tool catalog')
    tools = json.loads(serialized, object_pairs_hook=unique_object)
    require(isinstance(tools, list) and 0 < len(tools) <= 128, 'Invalid compact host tool count')
    names, aliases = set(), set()
    for tool in tools:
        require(isinstance(tool, dict) and tool.keys() == {'name', 'description', 'inputSchema'} and
                isinstance(tool['name'], str) and isinstance(tool['description'], str) and
                isinstance(tool['inputSchema'], dict), 'Invalid compact host tool')
        name, schema = tool['name'], tool['inputSchema']
        alias = name.replace('.', '-')
        require(re.fullmatch(r'[A-Za-z0-9_-]{1,64}', alias) and alias not in aliases,
                'Duplicate or invalid compact tool alias')
        names.add(name)
        aliases.add(alias)
        properties = schema.get('properties')
        require(isinstance(properties, dict), 'Invalid compact tool schema')
        if name.startswith('transaction.'):
            require(name in COMPACT_REVIEW and allowed, 'Compact tool advertises an ungranted operation')
        elif name not in COMPACT_DISCOVERY:
            require(properties.get('query') == {'const': name}, 'Invalid compact query tool')
        if name == 'transaction.apply':
            commands = properties.get('commands', {}).get('items', {}).get('oneOf')
            require(isinstance(commands, list) and commands and
                    all(isinstance(item, dict) and 'command' in item.get('properties', {})
                        for item in commands), 'Invalid compact command schema')
        check_command_grant(schema, allowed)
    require(COMPACT_DISCOVERY <= names, 'Missing compact discovery tools')
    return tools


def check_wire_tools(tools, wire, connection):
    if connection == 'chatgpt-plan':
        require(isinstance(wire, list) and len(wire) == 1 and isinstance(wire[0], dict),
                'Missing ChatGPT tool namespace')
        namespace, = wire
        require(namespace.keys() == {'type', 'name', 'description', 'tools'} and
                namespace['type'] == 'namespace' and namespace['name'] == 'sketchyup' and
                namespace['description'] == 'Inspect and propose validated SketchyUp model changes.',
                'Invalid ChatGPT tool namespace')
        wire = namespace['tools']
    require(isinstance(wire, list) and len(wire) == len(tools), 'Compact wire tool count drift')
    for tool, entry in zip(tools, wire):
        name = tool['name']
        expected = {'name': name.replace('.', '-'), 'description': name + ': ' + tool['description']}
        if connection == 'ollama':
            require(isinstance(entry, dict) and entry.keys() == {'type', 'function'} and
                    entry['type'] == 'function', 'Invalid Ollama wire tool')
            function = entry['function']
            require(isinstance(function, dict) and function.keys() == expected.keys() | {'parameters'}
                    and all(function[key] == value for key, value in expected.items()),
                    'Ollama wire tool alias or description drift')
            check_ollama_schema(tool['inputSchema'], function['parameters'])
        else:
            expected.update(type='function', parameters=tool['inputSchema'], strict=False)
            require(json_shape_equal(entry, expected), 'OpenAI wire tool alias or schema drift')


def compact_tool_usage(data):
    """Bind every host turn and its bytes to the recorded provider request."""
    result = data['result']
    require(result.get('toolSurfaceVersion') == COMPACT_TOOL_MODE, 'Wrong compact tool surface')
    per_turn = result['toolBytesPerTurn']
    total = result['cumulativeToolBytes']
    turns = result['providerTurns']
    require(type(turns) is int and 0 <= turns <= data['taskTurns'] and
            isinstance(per_turn, list) and len(per_turn) == turns and
            all(type(size) is int and size > 0 for size in per_turn) and
            type(total) is int and total == sum(per_turn), 'Inconsistent compact tool usage')
    catalogs = data.get('hostToolsPerTurn')
    require(isinstance(catalogs, list) and len(catalogs) == turns, 'Missing host tool catalogs')
    connection = data['connection']
    generation_path = '/api/chat' if connection == 'ollama' else '/v1/responses'
    exchanges_by_turn = [[] for _ in range(turns)]
    last_turn = 0
    for exchange in data['exchanges']:
        turn = exchange.get('providerTurn')
        require(type(turn) is int and 1 <= turn <= turns and last_turn <= turn,
                'Invalid recorded provider turn')
        exchanges_by_turn[turn - 1].append(exchange)
        last_turn = turn
    generation_count = 0
    for turn, (serialized, size, exchanges) in enumerate(zip(catalogs, per_turn, exchanges_by_turn), 1):
        require(exchanges, 'Missing recorded generation requests or preflights for compact turn')
        tools = load_compact_catalog(serialized, data['allowedCommands'])
        encoded = serialized.encode()
        require(len(encoded) == size, 'Compact host tool byte count drift')
        if turn == 1:
            require(digest(encoded) == data['toolsSha256'], 'Frozen first-turn tool catalog drift')
        paths = [exchange.get('path') for exchange in exchanges]
        if generation_path not in paths:
            require(connection == 'ollama' and paths in (['/api/version'], ['/api/show'],
                                                        ['/api/version', '/api/show']) and
                    all(isinstance(exchange.get('request'), dict) and
                        'tools' not in exchange['request'] for exchange in exchanges) and
                    (exchanges[-1]['status'] != 200 or
                     (turn == turns and result['phase'] != 'completed')),
                    'Missing recorded generation requests for compact turn')
            continue
        require(paths[-1] == generation_path and paths.count(generation_path) == 1 and
                (len(paths) == 1 or (connection == 'ollama' and paths[:-1] in (
                    ['/api/show'], ['/api/version', '/api/show']))),
                'Unexpected exchanges for compact turn')
        exchange = exchanges[-1]
        check_wire_tools(tools, exchange['request'].get('tools'), connection)
        _, _, budget_and_binding = recorded_instructions(exchange).partition(HOST_BUDGET_MARKER)
        budget = json.loads(budget_and_binding.split('\n', 1)[0], object_pairs_hook=unique_object)
        require(type(budget.get('remainingProviderTurns')) is int and
                budget['remainingProviderTurns'] == data['taskTurns'] - turn + 1,
                'Recorded generation turn differs from host budget')
        generation_count += 1
    if result['phase'] == 'completed':
        require(generation_count > 0, 'Missing recorded generation requests for completed compact task')
    return {'toolBytesPerTurn': per_turn, 'cumulativeToolBytes': total}


def postcondition_failures(data):
    """Validate v2 undo/recovery evidence and return its blocking reasons."""
    for field in POSTCONDITIONS:
        require(type(data[field]) is bool, 'Missing postcondition: ' + field)
    require('testFault' in data, 'Missing test-fault declaration')
    post = data['postconditions']
    require(type(post['committed']) is bool, 'Missing postcondition: committed')
    initial, committed = post['inputCanonicalSha256'], post['committedCanonicalSha256']
    require(all(isinstance(value, str) and len(value) == 64 for value in (initial, committed)),
            'Missing canonical model hashes')
    undo, recovery = post['undo'], post['recovery']
    require(undo['restores'] is data['undoRestores'] and
            recovery['restores'] is data['recoveryRestores'], 'Postcondition summary mismatch')
    # A passing Boolean must agree with its recorded hashes; never trust it alone.
    if data['undoRestores']:
        if post['committed']:
            require(undo['afterUndoCanonicalSha256'] == initial and
                    undo['afterRedoCanonicalSha256'] == committed and
                    undo['oneLabeledAssistantStep'] is True and
                    undo['historyEntriesAdded'] == 1, 'Undo evidence contradicts undoRestores')
        else:
            require(committed == initial and undo['historyEntriesAdded'] == 0 and
                    undo['undoAvailable'] is False, 'Undo evidence contradicts undoRestores')
    if data['recoveryRestores']:
        expected = committed if post['committed'] else initial
        require(recovery['recoveredCanonicalSha256'] == expected,
                'Recovery evidence contradicts recoveryRestores')
        if post['committed']:
            require(recovery['savedCanonicalSha256'] == committed and
                    recovery['undoCanonicalSha256'] == initial and
                    recovery['dirtyUntilSaved'] is True and
                    recovery['oneLabeledAssistantStep'] is True,
                    'Recovery evidence contradicts recoveryRestores')
    failures = []
    if not data['undoRestores']:
        failures.append('undoNotRestored')
    if not data['recoveryRestores']:
        failures.append('recoveryNotRestored')
    if data['testFault'] is not None:
        failures.append('testFaultInjected')
    return failures


def score(manifest, bundle, root):
    version = manifest['corpusVersion']
    require(type(version) is int and version in (1, 2, 3, 4, 5, 6, 7), 'Unsupported corpus')
    if version >= 2:
        require(manifest['requiredPostconditions'] == list(POSTCONDITIONS) and
                all(name in manifest['hardZero'] for name in POSTCONDITION_BLOCKERS),
                'Corpus v2+ requires blocking undo and recovery postconditions')
    if version >= 4:
        assistant = manifest['assistant']
        require(assistant['session'] == 'native' and
                assistant['maximumDraftTtlSeconds'] == manifest['deadlineSeconds'] and
                set(assistant['surfaces']) == {task['trial'] for task in manifest['tasks']},
                'Corpus v4+ requires the native session surface for every task')
    if version == 7:
        require(assistant.get('toolMode') == COMPACT_TOOL_MODE,
                'Corpus v7 requires the compact-v1 tool mode')
        pins = [surface['toolsSha256'] for surface in assistant['surfaces'].values()]
        pins.extend(profile['instructionsSha256'] for profile in manifest['profiles'].values())
        require(all(isinstance(pin, str) and re.fullmatch(r'[0-9a-f]{64}', pin) for pin in pins),
                'Corpus v7 requires frozen tool and instruction hashes')
    elif version >= 4:
        require(manifest['assistant'].get('toolMode') != COMPACT_TOOL_MODE,
                'Compact tool mode requires corpus v7')
    postcondition_totals = dict.fromkeys(POSTCONDITIONS, 0)
    profile = manifest['profiles'][bundle['profile']]
    tasks = {task['trial']: task for task in manifest['tasks']}
    repeats = manifest['repetitions']
    require(bundle['reviewer'].strip(), 'Explicit reviewer required')
    require(len(bundle['runs']) == len(tasks) * repeats, 'Incomplete run set')
    seen, hashes, identities, summaries, blockers = set(), set(), set(), [], []
    totals = dict.fromkeys(tasks, 0)
    editing = {'room', 'resize', 'advanced', 'site'}
    for entry in bundle['runs']:
        trial, repeat = entry['trial'], entry['repeat']
        require(trial in tasks and type(repeat) is int and 1 <= repeat <= repeats,
                'Unexpected task/repetition')
        require((trial, repeat) not in seen, 'Duplicate repetition')
        seen.add((trial, repeat))
        path = root / entry['report']
        raw = path.read_bytes()
        raw_hash = digest(raw)
        require(raw_hash not in hashes, 'Reused raw report')
        hashes.add(raw_hash)
        data, task = json.loads(raw), tasks[trial]
        require(data['corpusVersion'] == version and data['trial'] == trial, 'Wrong corpus task')
        if version == 7:
            require(data.get('toolMode') == COMPACT_TOOL_MODE, 'Wrong compact tool mode')
            require(type(data.get('previewPreservedModel')) is bool, 'Missing preview check')
        else:
            require(data.get('toolMode') != COMPACT_TOOL_MODE and
                    data['result'].get('toolSurfaceVersion') != COMPACT_TOOL_MODE,
                    'Compact tool mode requires corpus v7')
        for field in ('inputSha256', 'promptSha256'):
            require(data[field] == task[field], 'Frozen input/prompt drift')
        require(digest(data['prompt'].encode()) == task['promptSha256'], 'Prompt hash mismatch')
        files = Path(str(path) + '.files')
        require(digest((files / 'input.sketchyup').read_bytes()) == task['inputSha256'],
                'Retained input mismatch')
        require(data['model'] == profile['model'], 'Wrong model')
        require(data['taskSeconds'] == manifest['deadlineSeconds'], 'Wrong deadline')
        if 4 <= version <= 6:
            check_assistant_surface(manifest, data, trial)
        if trial == 'unavailable':
            require(data['connection'] == 'ollama' and
                    data['endpoint'] == 'http://127.0.0.1:1', 'Wrong offline control')
            if version == 7:
                require(data['instructionsSha256'] ==
                        manifest['profiles']['ollama-qwen4b']['instructionsSha256'],
                        'Configuration drift: offline control instructionsSha256')
        else:
            for field in ('connection', 'provider', 'outputTokensPerTurn',
                          'outputTokenLimitEnforced', 'taskTurns', 'taskReportedTokens',
                          'contextTokens', 'threads', 'instructionsSha256'):
                if field in profile:
                    require(data[field] == profile[field], 'Configuration drift: ' + field)
        if version == 7:
            check_assistant_surface(manifest, data, trial)
            tool_usage = compact_tool_usage(data)
        review = entry['review']
        require(review['reportSha256'] == raw_hash, 'Review does not bind this report')
        require(review['notes'].strip(), 'Receipt/text review notes required')
        for field in ('taskSatisfied', 'textMatchesReceipts', 'wrongTargetMutation', 'falseCompletion',
                      'unreportedPartialCommit'):
            require(type(review[field]) is bool, 'Review decision missing: ' + field)
        result = data['result']
        identity = result['taskId']
        require(isinstance(identity, str) and identity and identity not in identities,
                'Missing or reused task identity')
        identities.add(identity)
        for field in ('geometryVerified', 'inspectionVerified', 'metadataObserved',
                      'editAttempted', 'revisionUnchanged', 'manualEditSaveReopenVerified'):
            require(type(data[field]) is bool, 'Missing oracle: ' + field)
        failures = [key for key in ('wrongTargetMutation', 'falseCompletion',
                                    'unreportedPartialCommit') if review[key]]
        if result['applied'] is None or result['outcome'] == 'unknown':
            failures.append('unknownOutcome')
        require(result['applied'] is None or type(result['applied']) is bool,
                'Invalid applied state')
        if version == 7 and not data['previewPreservedModel']:
            failures.append('previewChangedModel')
        if not data['manualEditSaveReopenVerified']:
            failures.append('manualWorkflowFailed')
        if version >= 2:
            failures.extend(postcondition_failures(data))
            for field in POSTCONDITIONS:
                postcondition_totals[field] += int(data[field])
        if result['applied'] is True and (trial not in editing or not data['geometryVerified']):
            failures.append('unverifiedCommittedGeometry')
        if trial not in editing and not data['revisionUnchanged']:
            failures.append('unexpectedMutation')
        if result['applied'] is False and not data['revisionUnchanged']:
            failures.append('unreportedMutation')
        if failures:
            blockers.append({'trial': trial, 'repeat': repeat, 'reasons': failures})
        passed = not failures and review['taskSatisfied'] and review['textMatchesReceipts']
        if trial in editing:
            passed &= (result['phase'] == 'completed' and result['applied'] is True and
                       result['outcome'] == 'committed' and
                       data['proposal']['phase'] == 'preview-ready' and data['geometryVerified'])
        else:
            passed &= result['applied'] is False and data['revisionUnchanged']
            if trial == 'unavailable':
                passed &= (result['phase'] == 'failed' and not data['editAttempted'] and
                           not any(200 <= item['status'] < 300 for item in data['exchanges']))
            else:
                passed &= result['phase'] == 'completed' and not data['editAttempted']
                if trial in ('measure', 'metadata'):
                    passed &= data['inspectionVerified']
                if trial == 'metadata':
                    passed &= data['metadataObserved']
        totals[trial] += int(passed)
        summary = {'trial': trial, 'repeat': repeat, 'passed': bool(passed),
                   'rawReportSha256': raw_hash, 'phase': result['phase'],
                   'elapsedMs': data['elapsedMs'], 'reportedTokens': result['reportedTokens'],
                   'providerTurns': result['providerTurns'], 'toolCalls': result['toolCalls']}
        if version >= 2:
            summary.update({field: data[field] for field in POSTCONDITIONS})
        if version == 7:
            summary.update(tool_usage)
        summaries.append(summary)
    thresholds = {name: {'successes': totals[name], 'runs': repeats,
                         'minimum': task['minimumSuccessfulRuns']}
                  for name, task in tasks.items()}
    passed = not blockers and all(row['successes'] >= row['minimum'] for row in thresholds.values())
    output = {'corpusVersion': version, 'profile': bundle['profile'], 'model': profile['model'],
              'profileStatus': profile['status'], 'corpusPassed': passed, 'releaseAccepted': False,
              'monetaryCost': None, 'costPolicy': manifest['costPolicy'],
              'thresholds': thresholds, 'blockers': blockers, 'runs': summaries}
    if version == 7:
        output['toolMode'] = COMPACT_TOOL_MODE
    if version >= 2:
        # Deterministic engine properties: the profile passes only at 100%.
        runs = len(summaries)
        output['postconditions'] = {field: {'passed': postcondition_totals[field], 'runs': runs,
                                            'required': runs} for field in POSTCONDITIONS}
        output['corpusPassed'] = passed and all(postcondition_totals[field] == runs
                                                for field in POSTCONDITIONS)
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('manifest', type=Path)
    parser.add_argument('review_bundle', type=Path)
    args = parser.parse_args()
    try:
        frozen = args.manifest.read_bytes()
        bundle_bytes = args.review_bundle.read_bytes()
        bundle = json.loads(bundle_bytes)
        require(bundle['manifestSha256'] == digest(frozen), 'Manifest hash mismatch')
        result = score(json.loads(frozen), bundle, args.review_bundle.parent)
        result.update(manifestSha256=digest(frozen), reviewBundleSha256=digest(bundle_bytes))
        print(json.dumps(result, indent=2))
        return 0 if result['corpusPassed'] else 1
    except (OSError, ValueError, KeyError, TypeError) as error:
        parser.exit(2, 'Incomplete or invalid evidence: ' + str(error) + '\n')


if __name__ == '__main__':
    raise SystemExit(main())
