import React, { useEffect, useMemo, useState } from "react";
import { useQuery } from "@tanstack/react-query";
import { Alert, Modal, Select } from "antd";
import { queryKeys } from "../api/queryKeys";
import { getServerVersions, pullServerVersion } from "../api/serverApi";
import { updateNecessi } from "../api/updateVersionApi";
import { useApiMutation } from "../hooks/useApiMutation";
import { ContainerStatus, hasContainer } from "../types/container";
import type { ContainerInfo } from "../types/container";
import type { WorkstationInfo } from "../types/workstation";
import { compareDotVersions } from "../utils/compareDotVersions";
import { extractVersionFromContainerName } from "../utils/necessiContainerName";

interface UpdateNecessiModalProps {
  open: boolean;
  onClose: () => void;
  workstation: WorkstationInfo;
  serverId: string | null;
  container?: ContainerInfo;
}

const encodeVersionOption = (isLocal: boolean, version: string): string =>
  `${isLocal ? "l" : "r"}/${version}`;

interface ParsedVersionOption {
  isLocal: boolean;
  version: string;
}

const parseVersionOption = (value: string): ParsedVersionOption | null => {
  if (
    value.length < 3 ||
    (value[0] !== "l" && value[0] !== "r") ||
    value[1] !== "/"
  ) {
    return null;
  }
  return { isLocal: value[0] === "l", version: value.slice(2) };
};

// 「更新 necessi 服务」弹窗：版本列表来自服务器级 /api/server/versions
// （本地/远程分组）；远程版本先拉取再 deploy（backend 经 MQTT 下发
// update_necessi，agent 编排 停旧→删旧→建新→启动）
const UpdateNecessiModal: React.FC<UpdateNecessiModalProps> = ({
  open,
  onClose,
  workstation,
  serverId,
  container,
}) => {
  const [versionOption, setVersionOption] = useState<string>("");

  const versionListQuery = useQuery({
    queryKey: queryKeys.serverVersions(serverId),
    queryFn: () => getServerVersions({ id: serverId ?? "" }),
    enabled: open && serverId != null,
  });

  const versionOptions = useMemo(() => {
    const list = versionListQuery.data?.versions ?? [];
    const byNewest = (a: { version: string }, b: { version: string }) =>
      compareDotVersions(b.version, a.version);
    const localVersions = list
      .filter((item) => item.is_local)
      .slice()
      .sort(byNewest);
    const remoteVersions = list
      .filter((item) => !item.is_local)
      .slice()
      .sort(byNewest);
    const groups: {
      label: string;
      options: { value: string; label: string }[];
    }[] = [];
    if (localVersions.length > 0) {
      groups.push({
        label: "本地镜像",
        options: localVersions.map((item) => ({
          value: encodeVersionOption(true, item.version),
          label: item.version,
        })),
      });
    }
    if (remoteVersions.length > 0) {
      groups.push({
        label: "远程镜像",
        options: remoteVersions.map((item) => ({
          value: encodeVersionOption(false, item.version),
          label: item.version,
        })),
      });
    }
    return groups;
  }, [versionListQuery.data]);

  // 打开时预选当前容器版本
  useEffect(() => {
    if (!open) {
      setVersionOption("");
      return;
    }
    if (versionOption || !versionListQuery.data) {
      return;
    }
    const currentVersion = extractVersionFromContainerName(container?.name);
    if (!currentVersion) {
      return;
    }
    const found = versionListQuery.data.versions.find(
      (item) => item.version === currentVersion,
    );
    if (found) {
      setVersionOption(encodeVersionOption(found.is_local, currentVersion));
    }
  }, [open, versionListQuery.data, versionOption, container?.name]);

  const deployMutation = useApiMutation({
    mutationFn: async (data: { version: string; isLocal: boolean }) => {
      if (!data.isLocal) {
        await pullServerVersion({ id: serverId ?? "", version: data.version });
      }
      return updateNecessi({
        workstation_id: workstation.workstation_id,
        version: data.version,
      });
    },
    successMessage: (response) => response.message || "necessi更新成功",
    errorPrefix: "更新失败",
    invalidateKeys: [queryKeys.updateVersionData, queryKeys.workstations],
    onSuccess: () => onClose(),
  });

  const isContainerRunning =
    hasContainer(container) && container.status === ContainerStatus.RUNNING;

  const handleOk = () => {
    const parsed = parseVersionOption(versionOption);
    if (!parsed) {
      return;
    }
    deployMutation.mutate({ version: parsed.version, isLocal: parsed.isLocal });
  };

  return (
    <Modal
      title="更新 necessi 服务"
      open={open}
      onOk={handleOk}
      onCancel={onClose}
      okText="更新"
      cancelText="取消"
      confirmLoading={deployMutation.isPending}
      okButtonProps={{ disabled: !versionOption || versionListQuery.isPending }}
    >
      {isContainerRunning ? (
        <Alert
          type="warning"
          showIcon
          style={{ marginBottom: 16 }}
          message="更新将替换当前容器（agent 会自动停止旧容器），请确认现场已停线"
        />
      ) : null}
      {versionListQuery.isError ? (
        <Alert
          type="error"
          showIcon
          style={{ marginBottom: 16 }}
          message={versionListQuery.error.message}
        />
      ) : null}
      {versionListQuery.data?.message ? (
        <Alert
          type="warning"
          showIcon
          style={{ marginBottom: 16 }}
          message={versionListQuery.data.message}
        />
      ) : null}
      <Select
        style={{ width: "100%" }}
        placeholder="选择目标版本"
        value={versionOption || undefined}
        onChange={(value) => setVersionOption(value)}
        loading={versionListQuery.isPending}
        options={versionOptions}
        notFoundContent={
          versionListQuery.isPending ? "加载中..." : "暂无可用镜像"
        }
      />
    </Modal>
  );
};

export default UpdateNecessiModal;
