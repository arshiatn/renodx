# ci_builds

Builds add-ons of one commit of this repository on GitHub's standard Windows runners and runs its tests that need no graphics card (`ci/tests.json`).
`ci/request.json` names the commit, its build date and the add-ons; a push to this branch starts the run.
The result is the job log: exit code, warnings, first errors and SHA-256 of every shader and add-on. Nothing is uploaded.
