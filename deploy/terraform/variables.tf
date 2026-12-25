variable "subscription_id" {
  description = "Target Azure subscription identifier for studio capture infrastructure."
  type        = string
  default     = "00000000-0000-0000-0000-000000000000"
}

variable "environment" {
  description = "Deployment stage identifier."
  type        = string
  default     = "dev"
}

variable "location" {
  description = "Azure region for studio resources."
  type        = string
  default     = "westus2"
}

variable "resource_group_name" {
  description = "Resource group name for the camera intake platform."
  type        = string
  default     = "rg-camera-studio-dev"
}

variable "storage_account_name" {
  description = "Globally unique storage account name for title assets and community content."
  type        = string
  default     = "stcamerastudiodev01"
}

variable "acr_name" {
  description = "Container registry name for studio runtime images."
  type        = string
  default     = "acrcamerastudiodev01"
}

variable "aks_cluster_name" {
  description = "Managed Kubernetes cluster name for backend and dedicated server workloads."
  type        = string
  default     = "aks-camera-studio-dev"
}

variable "aks_dns_prefix" {
  description = "DNS prefix for the Kubernetes API server endpoint."
  type        = string
  default     = "camera-studio-dev"
}

variable "aks_node_count" {
  description = "Initial system node pool instance count."
  type        = number
  default     = 2
}

variable "aks_node_vm_size" {
  description = "Azure VM SKU for cluster worker nodes."
  type        = string
  default     = "Standard_D4s_v5"
}

variable "vnet_address_space" {
  description = "Virtual network CIDR blocks for studio cluster nodes."
  type        = list(string)
  default     = ["10.42.0.0/16"]
}

variable "aks_subnet_prefix" {
  description = "Subnet CIDR allocated to the AKS node pool."
  type        = string
  default     = "10.42.1.0/24"
}

variable "tags" {
  description = "Standard resource metadata tags."
  type        = map(string)
  default = {
    project    = "camera-intake"
    studio     = "capture-pipeline"
    managed_by = "terraform"
  }
}
