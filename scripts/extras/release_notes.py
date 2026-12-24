#!/usr/bin/env python3
"""Print the notes of an extras release: the pull requests merged since the last one.

Used by .github/workflows/publish-extras.yml. Reads pull requests as JSON on stdin, from
  gh pr list --state merged --base extras --limit 1000 --json number,title,mergeCommit
and keeps those whose merge commit is in this build and not in the release before it.

Usage: release_notes.py [--since <last release tag>] < pulls.json
"""

import argparse
import json
import subprocess
import sys


def commits_since(tag):
    """Every commit in HEAD, less those already in the release `tag` (None: no release yet)."""
    revisions = ['HEAD'] + ([f'^{tag}'] if tag else [])
    return set(subprocess.check_output(['git', 'rev-list', *revisions], text=True).split())


def release_notes(pulls, commits, since):
    merged = [pull for pull in pulls if (pull.get('mergeCommit') or {}).get('oid') in commits]
    merged.sort(key=lambda pull: pull['number'], reverse=True)
    heading = f'Merged since {since}' if since else 'Merged so far (first release)'
    lines = [f'- {pull["title"]} (#{pull["number"]})' for pull in merged]
    return '\n'.join([f'## {heading}', '', *(lines or ['No pull requests.'])]) + '\n'


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--since', default='', help='tag of the last release; empty for the first one')
    args = parser.parse_args()
    sys.stdout.write(release_notes(json.load(sys.stdin), commits_since(args.since), args.since))


if __name__ == '__main__':
    main()
