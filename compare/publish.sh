# Adds results to the page on the benchmarks branch, and starts that branch if
# there is none yet. GitHub runs this after every push to main.
#   bash compare/publish.sh table.txt speed.txt
set -euo pipefail

if git fetch origin benchmarks:benchmarks; then
  git worktree add page benchmarks
else
  git worktree add --orphan -b benchmarks page
fi
python compare/write_page.py "$1" "$2" page/README.md

git -C page add README.md
git -C page \
  -c user.name="github-actions[bot]" \
  -c user.email="41898282+github-actions[bot]@users.noreply.github.com" \
  commit -m "Times for $(git rev-parse --short HEAD)"
git push origin benchmarks
