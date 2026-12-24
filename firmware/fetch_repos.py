import argparse
import os
import subprocess
import json


def apply_repo_patch(path, patch_path):
    # Normalize Windows patch checkouts in memory; Git still handles the
    # dependency's own checkout line-ending rules.
    with open(patch_path, "rb") as patch_file:
        patch_data = patch_file.read().replace(b"\r\n", b"\n")

    command = ["git", "-C", path, "apply"]
    check_result = subprocess.run(
        command + ["--check", "-"], input=patch_data, capture_output=True
    )
    if check_result.returncode == 0:
        subprocess.run(command + ["-"], input=patch_data, check=True)
        print(f"Applied patch {patch_path} to {path}")
        return

    reverse_result = subprocess.run(
        command + ["--reverse", "--check", "-"],
        input=patch_data,
        capture_output=True,
    )
    if reverse_result.returncode == 0:
        print(f"Patch {patch_path} is already applied to {path}")
        return

    detail = check_result.stderr.decode(errors="replace").strip()
    raise RuntimeError(
        f"Patch {patch_path} cannot be applied to {path} and is not already applied. "
        f"Resolve the dependency changes before retrying.\n{detail}"
    )


def clone_or_update_repo(
    repo_url, path, ref=None, with_submodules=False, patch_paths=None
):
    if not os.path.exists(path):
        subprocess.run(["git", "clone", repo_url, path], check=True)
    else:
        subprocess.run(["git", "-C", path, "fetch"], check=True)

    if ref:
        subprocess.run(["git", "-C", path, "checkout", ref], check=True)

    if with_submodules:
        subprocess.run(
            ["git", "-C", path, "submodule", "update", "--init", "--recursive"],
            check=True,
        )

    # Apply patches in the configured order, against the same pinned checkout.
    for patch_path in patch_paths or []:
        patch_full_path = (
            patch_path
            if os.path.isabs(patch_path)
            else os.path.join(os.path.dirname(os.path.abspath(__file__)), patch_path)
        )
        apply_repo_patch(path, patch_full_path)


def fetch_dependencies(skip_patches=False):
    script_dir = os.path.dirname(os.path.abspath(__file__))
    config_path = os.path.join(script_dir, "repos.json")

    with open(config_path) as f:
        repos = json.load(f)

    for repo in repos:
        repo_path = os.path.join(script_dir, repo["path"])
        branch = repo.get("branch")
        with_submodules = repo.get("with_submodules", False)
        patches = []
        if not skip_patches:
            patches = repo.get("patches", [])
            # Backward compatibility for the original single-patch field.
            if not patches and repo.get("patch"):
                patches = [repo["patch"]]
        clone_or_update_repo(
            repo["url"], repo_path, branch, with_submodules, patches
        )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description="Fetch firmware dependencies")
    parser.add_argument(
        "--skip-patches",
        action="store_true",
        help="Fetch dependencies without applying repository patches",
    )
    args = parser.parse_args()
    fetch_dependencies(skip_patches=args.skip_patches)
